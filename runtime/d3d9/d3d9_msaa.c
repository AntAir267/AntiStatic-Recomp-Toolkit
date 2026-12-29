/* ANTI-ALIASING (option antialiasing = off | 2x | 4x | 8x; its default is the port's
   PORT_D3D9_ANTIALIASING, "off" unless set; from the L.A. Rush port by way of etm-native). For a game
   that draws its 3D scene into a texture of its own (then post effects and the HUD into the same
   texture, then one copy to the screen), with the device's own depth buffer. Direct3D 9 textures cannot be
   multisampled, so every render target the game draws to with that depth buffer is drawn instead
   into a multisampled twin (same size and format), with a multisampled twin of the depth buffer;
   the twin is resolved into the game's target when the game reads the target's texture (the post
   pass reads the scene while drawing over it; the copy to the screen reads it last) or draws to the
   target without its twin: three full-size resolves a frame, not one at every change of target.
   The game never sees the twins: it is told its own targets are bound. Targets with other depth
   buffers (the reflection cube, the shadow map) and the screen itself are left as they were.
   A game drawing its 3D straight into the back buffer never engages it unless its port sets
   PORT_D3D9_MSAA_BACKBUFFER (below). */
#include <stdlib.h>
#include "d3d9_bridge.h"
#include "options.h"
#ifndef PORT_D3D9_MSAA_KEEP_DEPTH
#define PORT_D3D9_MSAA_KEEP_DEPTH 0
#endif
/* PORT_D3D9_MSAA_BACKBUFFER 1: a game that draws its 3D straight into the back buffer with the
   device's own depth buffer (Enter the Matrix). The back buffer, and only it, has a twin, bound from
   the device's creation on and resolved into it before each present. Every other target is drawn as
   the game asks, with the device's own single-sampled depth buffer where the game leaves that bound:
   Enter the Matrix's Focus draws the player into a 512x512 texture that way (it clears the depth
   first), which a multisampled back buffer (the present parameters' MultiSampleType) breaks: a depth
   buffer of another sample count than its target can't be used [verified: its code, 0x7c007b; its
   settings loader reads a MULTISAMPLE setting and writes 0 over it]. What is drawn in screen
   coordinates (an XYZRHW FVF: menus, text, HUD, films) is drawn without multisampling, for the reason
   at overlay_set (told by the FVF only: a vertex declaration with POSITIONT is taken as 3D).
   The game reaching the back buffer itself (not by drawing) meets the real one: read (a copy out of it,
   a read-only lock), the twin is resolved into it first; written (a copy or fill into it, a lock for
   writing), or used with a depth buffer of the game's own, antialiasing goes off for that device, once,
   with a line in the log: a write isn't copied into the twin, whose next resolve would wipe it. The rest
   of that one frame is drawn without what the depth twin held. */
#ifndef PORT_D3D9_MSAA_BACKBUFFER
#define PORT_D3D9_MSAA_BACKBUFFER 0
#endif

/* a twin: the game's target, its multisampled twin, the target's texture (pointer only), and
   whether the twin may hold drawing not yet resolved into the target */
typedef struct { void *orig, *ms, *tex; int dirty; unsigned gen; volatile int dead; } Twin;
static Twin twins[16];          /* (slots: ms NULL is free) */
static int level;               /* the samples (0: off, or off after the device refused) */
static void *dev_ds, *dev_bb;   /* the device's own depth buffer and back buffer (pointers only) */
static void *ms_ds;             /* dev_ds's twin */
static void *want_rt, *want_ds; /* what the game has bound (referenced while bound) */
static void *host_rt;           /* the target bound at the device */
static Twin *bound;             /* the twin bound (NULL: none) */
static void *bb_dev;            /* the device whose back buffer has a twin (PORT_D3D9_MSAA_BACKBUFFER) */
static uint32_t game_msaa = TRUE;   /* the game's D3DRS_MULTISAMPLEANTIALIAS */
static int overlay;             /* drawing the overlay (below) */

static Twin *twin_of(void *dev, void *rt);
static HRESULT bind(void *dev, Twin *t, int rt_set);

#define REL(o) ((ULONG (*)(void *))VT(o)[2])(o)
#define ADDREF(o) ((ULONG (*)(void *))VT(o)[1])(o)

static void desc_of(void *surf, D3DSURFACE_DESC *d)
{
    ((HRESULT (*)(void *, D3DSURFACE_DESC *))VT(surf)[12])(surf, d);
}

/* after CreateDevice or Reset: the device's own buffers noted (its depth buffer is what is bound) */
void msaa_device(void *dev)
{
    extern const char *const d3d9_antialiasing_default;     /* (d3d9.c: PORT_D3D9_ANTIALIASING) */
    int n = atoi(option_str("antialiasing", d3d9_antialiasing_default));  /* ("4x": 4) */
    level = n == 2 || n == 4 || n == 8 ? n : 0;
    void *o = NULL;
    dev_ds = dev_bb = NULL;
    game_msaa = TRUE;                           /* (a device's starting state) */
    overlay = 0;
    if (((HRESULT (*)(void *, void **))VT(dev)[40])(dev, &o) >= 0 && o) {
        dev_ds = o;
        want_ds = o;                            /* (the reference Get gave) */
    }
    o = NULL;
    if (((HRESULT (*)(void *, UINT, UINT, D3DBACKBUFFER_TYPE, void **))VT(dev)[18])(dev, 0, 0, D3DBACKBUFFER_TYPE_MONO, &o) >= 0 && o) {
        dev_bb = o;
        REL(o);
    }
#if PORT_D3D9_MSAA_BACKBUFFER
    if (level && dev_ds && dev_bb) {
        ADDREF(dev_bb);
        want_rt = dev_bb;                       /* (what a new device has bound) */
        host_rt = dev_bb;
        Twin *t = twin_of(dev, dev_bb);
        if (t) bind(dev, t, 1);
        bb_dev = dev;
    } else {
        level = 0;
    }
#endif
}

static void twin_free(Twin *t)
{
    REL(t->ms);
    t->ms = t->orig = t->tex = NULL;
    t->dead = t->dirty = 0;
    t->gen++;                                   /* (its target's watcher, if it dies later, no longer counts) */
}

/* A twin goes with its target: the target carries a small object of ours as private data
   (D3DSPD_IUNKNOWN, as d3d9.c's death watchers), released by DXVK as the target is destroyed;
   the twin is then freed at the next binding. */
typedef struct { void **vt; Twin *t; unsigned gen; volatile long ref; } Watch;
static long __stdcall watch_qi(Watch *w, const GUID *g, void **o) { (void)g; *o = w; w->ref++; return 0; }
static unsigned long __stdcall watch_addref(Watch *w) { return (unsigned long)++w->ref; }
static unsigned long __stdcall watch_release(Watch *w)
{
    long r = --w->ref;
    if (r == 0) {
        if (w->t->gen == w->gen) w->t->dead = 1;
        free(w);
    }
    return (unsigned long)r;
}
static void *watch_vt[3] = {(void *)watch_qi, (void *)watch_addref, (void *)watch_release};
static const GUID watch_guid = {0x4c615275, 0x7368, 0x4d53, {0x41, 0x41, 0x54, 0x77, 0x69, 0x6e, 0x21, 0x21}};

static void watch(Twin *t)
{
    Watch *w = calloc(1, sizeof *w);
    w->vt = watch_vt;
    w->t = t;
    w->gen = t->gen;
    w->ref = 1;
    ((HRESULT (*)(void *, const GUID *, const void *, DWORD, DWORD))VT(t->orig)[4])(
        t->orig, &watch_guid, w, sizeof(void *), 1 /* D3DSPD_IUNKNOWN */);
    watch_release(w);                           /* (DXVK holds the only reference now) */
}

/* before Reset: everything of ours released (a reset fails while any is held) */
void msaa_reset(void)
{
    for (int i = 0; i < (int)(sizeof twins / sizeof *twins); i++)
        if (twins[i].ms) twin_free(&twins[i]);
    if (ms_ds) REL(ms_ds);
    if (want_rt) REL(want_rt);
    if (want_ds) REL(want_ds);
    ms_ds = want_rt = want_ds = host_rt = NULL;
    bound = NULL;
    bb_dev = NULL;
}

static void off_for_good(const char *what, HRESULT r)
{
    LOG(LOG_ALWAYS, "antialiasing %dx: %s failed (%08x): off", level, what, (unsigned)r);
    level = 0;
}

/* the twin of a target drawn with the device's depth buffer, made on first use (NULL: none) */
static Twin *twin_of(void *dev, void *rt)
{
    if (!level || (rt == dev_bb) != PORT_D3D9_MSAA_BACKBUFFER) return NULL;
    D3DSURFACE_DESC d, dd;
    desc_of(rt, &d);
    if (d.MultiSampleType != D3DMULTISAMPLE_NONE || !(d.Usage & D3DUSAGE_RENDERTARGET)) return NULL;
    if (!ms_ds) {
        desc_of(dev_ds, &dd);
        HRESULT r = ((HRESULT (*)(void *, UINT, UINT, D3DFORMAT, D3DMULTISAMPLE_TYPE, DWORD, BOOL, void **, HANDLE *))VT(dev)[29])(
            dev, dd.Width, dd.Height, dd.Format, (D3DMULTISAMPLE_TYPE)level, 0, FALSE, &ms_ds, NULL);
        if (r < 0) { ms_ds = NULL; off_for_good("the depth buffer", r); return NULL; }
        LOG(LOG_ALWAYS, "antialiasing %dx: depth buffer %ux%u", level, dd.Width, dd.Height);
    }
    Twin *t = NULL;
    for (int i = 0; i < (int)(sizeof twins / sizeof *twins); i++) {
        if (twins[i].ms && twins[i].dead) {
            LOG(LOG_ALWAYS, "antialiasing %dx: a target gone, its twin freed", level);
            twin_free(&twins[i]);
        }
        if (twins[i].ms && twins[i].orig == rt) return &twins[i];
        if (!twins[i].ms && !t) t = &twins[i];
    }
    if (!t) return NULL;
    HRESULT r = ((HRESULT (*)(void *, UINT, UINT, D3DFORMAT, D3DMULTISAMPLE_TYPE, DWORD, BOOL, void **, HANDLE *))VT(dev)[28])(
        dev, d.Width, d.Height, d.Format, (D3DMULTISAMPLE_TYPE)level, 0, FALSE, &t->ms, NULL);
    if (r < 0) { t->ms = NULL; off_for_good("a target", r); return NULL; }
    t->orig = rt;
    void *tex = NULL;
    if (((HRESULT (*)(void *, const GUID *, void **))VT(rt)[11])(rt, &IID_IDirect3DTexture9, &tex) >= 0 && tex) {
        t->tex = tex;
        REL(tex);
    }
    if (rt != dev_bb) watch(t);                 /* (the back buffer goes with the device: msaa_reset) */
    LOG(LOG_ALWAYS, "antialiasing %dx: target %ux%u (format %u)", level, d.Width, d.Height, d.Format);
    return t;
}

/* The overlay (the HUD, menus, text) is drawn as it always was, without multisampling (DXVK then
   puts every sample at the pixel's centre): multisampled, a quad's border pixels are shaded with
   texture coordinates from past its edge (a line along LA Rush's minimap square). The overlay pass
   is taken to start with a clear of only the depth and stencil buffers (LA Rush's 2D view,
   0x55e030 with view flag 0x2000); it lasts until another target is set. A game whose overlay
   starts otherwise gets it multisampled. */
static void overlay_set(void *dev, int on)
{
    overlay = on;
    ((HRESULT (*)(void *, D3DRENDERSTATETYPE, DWORD))VT(dev)[57])(dev, D3DRS_MULTISAMPLEANTIALIAS, on ? FALSE : game_msaa);
}

/* the twin's drawing into the game's target (still dirty while bound: drawing goes on) */
static void resolve(void *dev, Twin *t)
{
    ((HRESULT (*)(void *, void *, const RECT *, void *, const RECT *, D3DTEXTUREFILTERTYPE))VT(dev)[34])(
        dev, t->ms, NULL, t->orig, NULL, D3DTEXF_NONE);
    t->dirty = t == bound;
}

static Twin *twin_with(void *rt)
{
    for (int i = 0; i < (int)(sizeof twins / sizeof *twins); i++)
        if (twins[i].ms && twins[i].orig == rt && !twins[i].dead) return &twins[i];
    return NULL;
}

/* what the game has bound, put at the device: with t, its twin and the depth buffer's twin. The
   twin is chosen when the depth buffer is set (the game sets a target, then its depth buffer: a
   target set while the last pass's depth buffer is still bound is not taken as drawn with it). */
static HRESULT bind(void *dev, Twin *t, int rt_set)
{
    void *rt = t ? t->ms : want_rt, *ds = t && want_ds ? ms_ds : want_ds;
    if (t != bound && overlay && !PORT_D3D9_MSAA_BACKBUFFER) overlay_set(dev, 0);
    if (!t) {                                   /* (drawn to without its twin: the twin's first) */
        Twin *o = twin_with(want_rt);
        if (o && o->dirty) resolve(dev, o);
    }
    bound = t;
    if (t) t->dirty = 1;
    HRESULT r = 0;
    if (rt_set || rt != host_rt) {
        /* (setting a target resets the viewport: kept when the game did not set one) */
        D3DVIEWPORT9 vp;
        int keep = !rt_set && ((HRESULT (*)(void *, D3DVIEWPORT9 *))VT(dev)[48])(dev, &vp) >= 0;
        r = ((HRESULT (*)(void *, DWORD, void *))VT(dev)[37])(dev, 0, rt);
        if (keep) ((HRESULT (*)(void *, const D3DVIEWPORT9 *))VT(dev)[47])(dev, &vp);
        host_rt = rt;
    }
    HRESULT r2 = ((HRESULT (*)(void *, void *))VT(dev)[39])(dev, ds);
    return rt_set ? r : r2;
}

/* before a present, before a picture of the frame is taken, and before the game reads the back buffer:
   its twin resolved into it */
void msaa_present(void)
{
    if (!PORT_D3D9_MSAA_BACKBUFFER || !level || !bb_dev) return;
    Twin *t = twin_with(dev_bb);
    if (t && t->dirty) resolve(bb_dev, t);
}

#if PORT_D3D9_MSAA_BACKBUFFER
/* off for this device: the picture so far resolved, what the game asked for bound as it is, ours freed */
static HRESULT backbuffer_off(void *dev, const char *why, int rt_set)
{
    LOG(LOG_ALWAYS, "antialiasing %dx: %s: off", level, why);
    msaa_present();
    if (overlay) overlay_set(dev, 0);
    RECT sc;                                    /* (setting a target resets the scissor too) */
    int keep = !rt_set && ((HRESULT (*)(void *, RECT *))VT(dev)[76])(dev, &sc) >= 0;
    HRESULT r = bind(dev, NULL, rt_set);
    if (keep) ((HRESULT (*)(void *, const RECT *))VT(dev)[75])(dev, &sc);
    level = 0;
    for (int i = 0; i < (int)(sizeof twins / sizeof *twins); i++)
        if (twins[i].ms) twin_free(&twins[i]);
    if (ms_ds) REL(ms_ds);
    if (want_rt) REL(want_rt);
    if (want_ds) REL(want_ds);
    ms_ds = want_rt = want_ds = host_rt = NULL;
    return r;
}

/* the target and depth buffer the game has bound, at the device */
static HRESULT bind_backbuffer_mode(void *dev, int rt_set)
{
    int bb = want_rt == dev_bb;
    if (bb && want_ds && want_ds != dev_ds)     /* (its samples can't match the twin's) */
        return backbuffer_off(dev, "the back buffer drawn with a depth buffer of the game's own", rt_set);
    return bind(dev, bb ? twin_of(dev, dev_bb) : NULL, rt_set);
}
#endif

/* the game is about to write the surface itself (what: how) */
void msaa_surface_write(void *surf, const char *what)
{
#if PORT_D3D9_MSAA_BACKBUFFER
    if (level && bb_dev && surf && surf == dev_bb) backbuffer_off(bb_dev, what, 0);
#else
    (void)surf; (void)what;
#endif
}

/* ... or to read it */
void msaa_surface_read(void *surf)
{
    if (PORT_D3D9_MSAA_BACKBUFFER && surf && surf == dev_bb) msaa_present();
}

/* the vertices to come are in screen coordinates (an XYZRHW FVF), or not */
void msaa_screen_space(void *dev, int on)
{
    if (PORT_D3D9_MSAA_BACKBUFFER && level && on != overlay) overlay_set(dev, on);
}

uint32_t msaa_render_state(uint32_t state, uint32_t value)
{
    (void)state;
    game_msaa = value;
    return overlay ? FALSE : value;
}

#if PORT_D3D9_MSAA_KEEP_DEPTH
/* A clear of the device's own depth buffer while no twin is bound (Nitronic Rush clears it with the
   back buffer set, then draws its depth and scene passes into twins without clearing again) is
   made in its twin too, with a twin's target bound for it and the game's viewport and scissor rect
   kept; else the twin keeps its first contents and every depth-tested draw fails (only the sky,
   drawn without depth, and the HUD showed). */
static void clear_ms_ds(void *dev, DWORD n, const D3DRECT *rects, DWORD flags, float z, DWORD stencil)
{
    void *ms = NULL;
    for (int i = 0; i < (int)(sizeof twins / sizeof *twins) && !ms; i++)
        if (twins[i].ms) ms = twins[i].ms;
    if (!ms) return;
    D3DVIEWPORT9 vp;
    RECT sc;
    int have_vp = ((HRESULT (*)(void *, D3DVIEWPORT9 *))VT(dev)[48])(dev, &vp) >= 0;
    int have_sc = ((HRESULT (*)(void *, RECT *))VT(dev)[76])(dev, &sc) >= 0;
    ((HRESULT (*)(void *, DWORD, void *))VT(dev)[37])(dev, 0, ms);
    ((HRESULT (*)(void *, void *))VT(dev)[39])(dev, ms_ds);
    if (have_vp) ((HRESULT (*)(void *, const D3DVIEWPORT9 *))VT(dev)[47])(dev, &vp);
    if (have_sc) ((HRESULT (*)(void *, const RECT *))VT(dev)[75])(dev, &sc);
    ((HRESULT (*)(void *, DWORD, const D3DRECT *, DWORD, D3DCOLOR, float, DWORD))VT(dev)[43])(
        dev, n, rects, flags & (D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL), 0, z, stencil);
    ((HRESULT (*)(void *, DWORD, void *))VT(dev)[37])(dev, 0, host_rt);
    ((HRESULT (*)(void *, void *))VT(dev)[39])(dev, want_ds);
    if (have_vp) ((HRESULT (*)(void *, const D3DVIEWPORT9 *))VT(dev)[47])(dev, &vp);
    if (have_sc) ((HRESULT (*)(void *, const RECT *))VT(dev)[75])(dev, &sc);
}
#endif

HOSTFN(sp_IDirect3DDevice9_Clear, 7)
{
    void *self = d3d_host(ARG(0));
    if (!PORT_D3D9_MSAA_BACKBUFFER && bound && !(ARG(3) & D3DCLEAR_TARGET) && !overlay)
        overlay_set(self, 1);
    if (log_mask & LOG_D3D) {
        static int n;
        if (n++ < 400)
            LOG(LOG_D3D, "msaa: Clear flags %x (%u rects); twin %s, depth %s", (unsigned)ARG(3), (unsigned)ARG(1),
                bound ? "bound" : "none", !want_ds ? "none" : want_ds == dev_ds ? "the device's own" : "the game's own");
    }
    uint32_t r = (uint32_t)((HRESULT (*)(void *, DWORD, const D3DRECT *, DWORD, D3DCOLOR, float, DWORD))VT(self)[43])(
        self, ARG(1), (const D3DRECT *)(uintptr_t)ARG(2), ARG(3), ARG(4), d3d_argf(c, 5), ARG(6));
#if PORT_D3D9_MSAA_KEEP_DEPTH
    if (level && ms_ds && !bound && host_rt && want_ds == dev_ds && (ARG(3) & (D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL)))
        clear_ms_ds(self, ARG(1), (const D3DRECT *)(uintptr_t)ARG(2), ARG(3), d3d_argf(c, 5), ARG(6));
#endif
    return r;
}

/* --log d3d: what the game binds, at each change of target or depth surface (the first 400): sizes,
   formats, usage, whether the depth surface is the device's own and the target a texture's, and
   which twin went to the device. For a game where antialiasing never engages (Nitronic Rush) */
static void bind_trace(const char *what, void *rt, void *ds)
{
    static int n;
    static void *last_rt, *last_ds;
    if (!(log_mask & LOG_D3D) || n >= 400 || (rt == last_rt && ds == last_ds))
        return;
    n++;
    last_rt = rt;
    last_ds = ds;
    char a[96] = "none", b[96] = "none";
    D3DSURFACE_DESC d;
    if (rt) {
        desc_of(rt, &d);
        void *tex = NULL;
        int is_tex = ((HRESULT (*)(void *, const GUID *, void **))VT(rt)[11])(rt, &IID_IDirect3DTexture9, &tex) >= 0 && tex;
        if (tex) REL(tex);
        snprintf(a, sizeof a, "%ux%u fmt %u usage %x ms %u%s%s", d.Width, d.Height, d.Format, (unsigned)d.Usage,
                 d.MultiSampleType, rt == dev_bb ? " (the back buffer)" : "", is_tex ? " (a texture's)" : "");
    }
    if (ds) {
        desc_of(ds, &d);
        snprintf(b, sizeof b, "%ux%u fmt %u ms %u%s", d.Width, d.Height, d.Format, d.MultiSampleType,
                 ds == dev_ds ? " (the device's own)" : " (the game's own)");
    }
    LOG(LOG_D3D, "msaa: %s: target %s, depth %s; twin %s", what, a, b, bound ? "bound" : "none");
}

static void want(void **slot, void *o)
{
    if (o) ADDREF(o);
    if (*slot) REL(*slot);
    *slot = o;
}

HOSTFN(sp_IDirect3DDevice9_SetRenderTarget, 3)
{
    void *self = d3d_host(ARG(0));
    void *rt = d3d_host_or_null(ARG(2));
    if (!level || ARG(1) != 0 || !rt)           /* (off, more targets at once, or none: as asked) */
        return (uint32_t)((HRESULT (*)(void *, DWORD, void *))VT(self)[37])(self, ARG(1), rt);
    want(&want_rt, rt);
#if PORT_D3D9_MSAA_BACKBUFFER
    uint32_t rb = (uint32_t)bind_backbuffer_mode(self, 1);
    bind_trace("SetRenderTarget", want_rt, want_ds);
    return rb;
#endif
    /* (the same target again, as the HUD does for each of its parts: its twin kept, unresolved) */
    Twin *t = bound && bound->orig == rt && want_ds == dev_ds ? bound : NULL;
#if PORT_D3D9_MSAA_KEEP_DEPTH
    /* PORT_D3D9_MSAA_KEEP_DEPTH 1: a game that sets its targets and keeps the device's own depth
       buffer bound, never setting it again (Nitronic Rush: no SetDepthStencilSurface at all), gets
       the twin when the target is set, for a target of the depth buffer's size (its scene and depth
       passes; not its smaller bloom chain). Off by default: a game that sets a target while the
       last pass's depth buffer is still bound, then its own (LA Rush), would have a twin resolved
       into a pass drawn with another depth buffer. */
    if (!t && want_ds == dev_ds && rt != dev_bb) {
        D3DSURFACE_DESC d, dd;
        desc_of(rt, &d);
        desc_of(dev_ds, &dd);
        if (d.Width == dd.Width && d.Height == dd.Height)
            t = twin_of(self, rt);
    }
#endif
    uint32_t r = (uint32_t)bind(self, t, 1);
    bind_trace("SetRenderTarget", want_rt, want_ds);
    return r;
}

HOSTFN(sp_IDirect3DDevice9_SetDepthStencilSurface, 2)
{
    void *self = d3d_host(ARG(0));
    void *ds = d3d_host_or_null(ARG(1));
    if (!level)
        return (uint32_t)((HRESULT (*)(void *, void *))VT(self)[39])(self, ds);
    want(&want_ds, ds);
    if (!want_rt) {                             /* (no target set yet: the device's own is bound) */
        bind_trace("SetDepthStencilSurface (no target set)", NULL, want_ds);
        return (uint32_t)((HRESULT (*)(void *, void *))VT(self)[39])(self, want_ds);
    }
#if PORT_D3D9_MSAA_BACKBUFFER
    uint32_t r = (uint32_t)bind_backbuffer_mode(self, 0);
#else
    uint32_t r = (uint32_t)bind(self, want_ds && want_ds == dev_ds ? twin_of(self, want_rt) : NULL, 0);
#endif
    bind_trace("SetDepthStencilSurface", want_rt, want_ds);
    return r;
}

HOSTFN(sp_IDirect3DDevice9_GetRenderTarget, 3)
{
    void *self = d3d_host(ARG(0));
    void *o = NULL;
    uint32_t r;
    if (ARG(1) == 0 && bound) {                 /* (the game's own, not its twin) */
        o = want_rt;
        ADDREF(o);
        r = 0;
    } else {
        r = (uint32_t)((HRESULT (*)(void *, DWORD, void **))VT(self)[38])(self, ARG(1), ARG(2) ? &o : NULL);
    }
    if (ARG(2)) W32(ARG(2), o ? d3d_wrap(DK_IDirect3DSurface9, o) : 0);
    return r;
}

HOSTFN(sp_IDirect3DDevice9_GetDepthStencilSurface, 2)
{
    void *self = d3d_host(ARG(0));
    void *o = NULL;
    uint32_t r;
    if (bound && want_ds) {
        o = want_ds;
        ADDREF(o);
        r = 0;
    } else {
        r = (uint32_t)((HRESULT (*)(void *, void **))VT(self)[40])(self, ARG(1) ? &o : NULL);
    }
    if (ARG(1)) W32(ARG(1), o ? d3d_wrap(DK_IDirect3DSurface9, o) : 0);
    return r;
}

/* reading a target's texture: what its twin holds resolved into it first */
HOSTFN(sp_IDirect3DDevice9_SetTexture, 3)
{
    void *self = d3d_host(ARG(0));
    void *tex = d3d_host_or_null(ARG(2));
    if (tex)
        for (int i = 0; i < (int)(sizeof twins / sizeof *twins); i++)
            if (twins[i].dirty && twins[i].tex == tex) { resolve(self, &twins[i]); break; }
    return (uint32_t)((HRESULT (*)(void *, DWORD, void *))VT(self)[65])(self, ARG(1), tex);
}

/* the copies and fills that may reach the back buffer (msaa_surface_read, msaa_surface_write) */
static uint32_t copied(const char *what, HRESULT r)
{
    if (r < 0 && (uint32_t)r != 0x8876086au) LOG(LOG_D3D, "IDirect3DDevice9::%s -> %08x", what, (unsigned)r);
    return (uint32_t)r;
}

HOSTFN(sp_IDirect3DDevice9_UpdateSurface, 5)
{
    void *self = d3d_host(ARG(0)), *src = d3d_host_or_null(ARG(1)), *dst = d3d_host_or_null(ARG(3));
    msaa_surface_write(dst, "UpdateSurface into the back buffer");
    return copied("UpdateSurface", ((HRESULT (*)(void *, void *, const RECT *, void *, const POINT *))VT(self)[30])(
        self, src, (const RECT *)(uintptr_t)ARG(2), dst, (const POINT *)(uintptr_t)ARG(4)));
}

HOSTFN(sp_IDirect3DDevice9_GetRenderTargetData, 3)
{
    void *self = d3d_host(ARG(0)), *src = d3d_host_or_null(ARG(1));
    msaa_surface_read(src);
    return copied("GetRenderTargetData", ((HRESULT (*)(void *, void *, void *))VT(self)[32])(
        self, src, d3d_host_or_null(ARG(2))));
}

HOSTFN(sp_IDirect3DDevice9_StretchRect, 6)
{
    void *self = d3d_host(ARG(0)), *src = d3d_host_or_null(ARG(1)), *dst = d3d_host_or_null(ARG(3));
    msaa_surface_read(src);
    msaa_surface_write(dst, "StretchRect into the back buffer");
    return copied("StretchRect", ((HRESULT (*)(void *, void *, const RECT *, void *, const RECT *, D3DTEXTUREFILTERTYPE))VT(self)[34])(
        self, src, (const RECT *)(uintptr_t)ARG(2), dst, (const RECT *)(uintptr_t)ARG(4), (D3DTEXTUREFILTERTYPE)ARG(5)));
}

HOSTFN(sp_IDirect3DDevice9_ColorFill, 4)
{
    void *self = d3d_host(ARG(0)), *surf = d3d_host_or_null(ARG(1));
    msaa_surface_write(surf, "ColorFill of the back buffer");
    return copied("ColorFill", ((HRESULT (*)(void *, void *, const RECT *, D3DCOLOR))VT(self)[35])(
        self, surf, (const RECT *)(uintptr_t)ARG(2), (D3DCOLOR)ARG(3)));
}
