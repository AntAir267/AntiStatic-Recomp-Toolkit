/* runtime/vk9/vk_spv.c's shader model 2 (tests/vk9/sm2/run.sh builds it with the standalone runtime.h here
   and checks every module with spirv-val). The compiler's words are saved as .raw, the three device
   variants as .spv. Hand-written bytecode, no game shaders (GPT-6.3-Astra for the Vampire: Bloodlines
   port, 2026-12-16). */
#include "vk_abi.h"
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define LEN(a) (sizeof(a) / sizeof((a)[0]))
#define VS20 0xfffe0200u
#define PS20 0xffff0200u
#define END  0xffffu
#define OP(op,n) ((op) | ((n) << 24))
#define CTRL(op,n,c) (OP(op,n) | ((c) << 16))
#define REG(t,n) (0x80000000u | (((t) & 7u) << 28) | (((t) & 24u) << 8) | (n))
#define D(t,n,m) (REG(t,n) | ((m) << 16))
#define S(t,n) D(t,n,0xe4)
#define X(t,n) D(t,n,0)
#define Y(t,n) D(t,n,0x55)
#define W(t,n) D(t,n,0xff)
#define DCL(u,t,n) OP(31,2), 0x80000000u | (u), D(t,n,15)
#define SAMPLER(k,n) DCL((k) << 27, SAM, n)
enum { R, V, C, T, RAST, COLOR, TEX, I, OC, DEPTH, SAM, B = 14 };

static const uint32_t vs_math[] = {
    VS20, 0x0002fffe, END, 0x80000000u,             /* comment */
    DCL(0,V,0), DCL(3,V,15), DCL(5 | (7 << 16),V,4),
    OP(81,5), D(C,120,15), 0x3f800000, 0xbf800000, 0, 0x3f000000,
    OP(35,2), D(R,0,15), S(V,15) | (1 << 24),       /* abs */
    OP(36,2), D(R,1,7), S(R,0),                    /* nrm */
    OP(33,3), D(R,2,7), S(R,1), S(C,120),           /* crs */
    OP(32,3), D(R,2,8), Y(R,1), W(C,120),           /* pow */
    OP(37,4), D(R,3,3), X(R,2), S(C,1), S(C,2),    /* sincos */
    OP(34,4), D(R,4,15), S(R,2), S(R,5), S(R,6),   /* sgn */
    OP(4,4), D(COLOR,0,15), S(R,2), S(R,4), S(C,255),
    OP(1,2), D(TEX,7,3), S(R,3),
    OP(1,2), D(TEX,7,12), S(V,4),
    OP(1,2), D(RAST,0,15), S(V,0), END
};

static const uint32_t vs_relative[] = {
    VS20, DCL(0,V,0), DCL(2,V,1),
    OP(81,5), D(C,200,15), 0, 1, 0x80000000u, 0x3f800000,
    OP(46,2), D(T,0,2), S(V,1),                     /* mova a0.y, v1 */
    OP(20,4), D(RAST,0,15), S(V,0), S(C,12) | 0x2000, Y(T,0),
    OP(2,4), D(TEX,0,15), S(C,0) | 0x2000, Y(T,0), S(C,200), END
};

/* dst (1, a.y * b.y, a.z, b.w), as a light's distance terms use it */
static const uint32_t vs_dst[] = {
    VS20, DCL(0,V,0),
    OP(17,3), D(R,0,15), S(V,0), S(C,3),
    OP(9,3), D(TEX,0,1), S(R,0), S(C,4),            /* dp4 */
    OP(1,2), D(RAST,0,15), S(V,0), END
};

static const uint32_t ps_math[] = {
    PS20, DCL(0,V,1), DCL(0,T,0),
    OP(81,5), D(C,1,15), 0x40000000, 0x3e800000, 0xbf000000, 0,
    OP(18,4), D(R,11,15) | (3 << 20), S(V,1), S(C,31), S(C,1),  /* lrp_sat_pp */
    OP(90,4), D(R,0,15), S(T,0), S(R,11), Y(C,1),
    OP(88,4), D(R,1,15), S(R,0), D(R,11,0x1b) | (11 << 24), S(V,1) | (12 << 24),
    OP(65,1), D(R,1,8),                             /* texkill r1.w */
    OP(1,2), D(DEPTH,0,1), X(R,0),
    OP(1,2), D(OC,0,7), S(R,1),
    OP(1,2), D(OC,0,8), W(C,1), END
};

static const uint32_t ps_tex[] = {
    PS20, OP(31,2), 0x80000000u, D(T,5,15) | (4 << 20), DCL(0,T,0),
    SAMPLER(2,0), SAMPLER(3,3), SAMPLER(4,7),
    CTRL(66,3,1), D(R,0,15), S(T,5), S(SAM,0),     /* texldp */
    OP(66,3), D(R,1,15), S(T,0), S(SAM,3),         /* texld */
    CTRL(66,3,2), D(R,2,15), S(R,0), S(SAM,7),     /* texldb */
    OP(65,1), D(T,5,15),
    OP(4,4), D(R,3,15), S(R,0), S(R,1), S(R,2),
    OP(1,2), D(OC,0,15), S(R,3), END
};

/* shader model 1.4 (its instructions carry no length): a bumped reflection as games write it: the normal
   turned by three coordinates, the reflected ray looked up in the second phase, a co-issued pair */
#define PS14V 0xffff0104u
#define DW(t,n) (D(t,n,0xf4) | (10u << 24))         /* t_dw.xyw */
#define BX2 (4u << 24)
static const uint32_t ps14_reflect[] = {
    PS14V, 66, D(R,0,15), S(T,0), 64, D(R,1,7), S(T,1), 64, D(R,2,7), S(T,2), 64, D(R,3,7), S(T,3),
    66, D(R,4,15), S(T,4),
    8, D(R,5,1), S(R,1), S(R,0) | BX2, 8, D(R,5,2), S(R,2), S(R,0) | BX2, 8, D(R,5,4), S(R,3), S(R,0) | BX2,
    8, D(R,3,7) | (1u << 24), S(R,5), S(R,4) | BX2, 5, D(R,3,7), S(R,5), S(R,3),
    4, D(R,2,7), S(R,4) | (5u << 24), S(R,5), S(R,3),
    0xfffd, 66, D(R,3,15), S(R,2),
    5, D(R,0,7), S(R,3), S(C,0), 1 | (1u << 30), D(R,0,8), W(C,0), END
};
static const uint32_t ps14_proj[] = {               /* projected; every sampler; an out-of-range def; cnd by component */
    PS14V, 81, D(C,2,15), 0x40000000, 0xc0000000, 0x3f000000, 0x3f800000,
    66, D(R,0,15), S(T,0), 66, D(R,2,15), DW(T,2), 66, D(R,5,15), D(T,5,0xa4) | (9u << 24),
    80, D(R,1,15), S(R,0), S(R,2), S(C,2), 5, D(R,0,15), S(R,1), S(R,5), 5, D(R,0,15), S(R,0), S(V,1), END
};
static const uint32_t ps14_rest[] = {               /* bem, texkill of a temporary, texdepth */
    PS14V, 66, D(R,1,15), S(T,1), 64, D(R,2,7), S(T,0), 89, D(R,2,3), S(R,2), S(R,1) | BX2,
    0xfffd, 66, D(R,0,15), S(R,2), 65, D(R,1,15), 64, D(R,5,7), S(T,3), 87, D(R,5,15), END
};

static const uint32_t ps_flow[] = {
    PS20 | 1, DCL(0,V,0),
    OP(47,2), D(B,15,15), 1,                       /* defb */
    OP(48,5), D(I,15,15), 0xffffffffu, 3, 0, 1,     /* defi */
    OP(1,2), D(R,31,15), S(V,0),
    OP(38,1), Y(I,15),                              /* rep i15.y */
    CTRL(41,2,5), X(R,31), X(C,1),                 /* if_ne */
    OP(5,3), D(R,31,15), S(R,31), S(C,2),
    OP(42,0),                                      /* else */
    OP(2,3), D(R,31,15), S(R,31), S(C,3),
    OP(43,0), OP(39,0),                            /* endif, endrep */
    CTRL(41,2,3), W(R,31), W(C,0),                 /* if_ge */
    OP(1,2), D(OC,0,15), S(R,31),
    OP(43,0), END
};

/* vk_spv_compile returns the runtime's intermediate module. In the full float
   controls variant, NoContraction becomes FPFastMathMode None. The other two
   omit FPFastMathDefault (d3d2spv.py variant). */
enum { RAW, BASE, FC, FC2 };
static void save(const VkShaderMeta *m, const char *name, int variant)
{
    static const char *suffix[] = {".raw", ".base.spv", ".fc.spv", ".fc2.spv"};
    char path[128];
    snprintf(path, sizeof path, "%s%s", name, suffix[variant]);
    FILE *f = fopen(path, "wb");
    assert(f);
    const uint32_t *w = m->words;
    if (variant == RAW) {
        assert(fwrite(w, 4, m->nwords, f) == m->nwords);
        assert(!fclose(f));
        return;
    }
    assert(fwrite(w, 4, 5, f) == 5);
    for (uint32_t i = 5; i < m->nwords; ) {
        const uint32_t *p = w + i;
        uint32_t n = p[0] >> 16, op = p[0] & 65535;
        assert(n && n <= m->nwords - i);
        i += n;
        if (variant != FC2 && ((op == 17 && p[1] == 6029) || (op == 331 && p[2] == 6028) ||
                               (op == 10 && !strcmp((const char *)(p + 1), "SPV_KHR_float_controls2")))) continue;
        if (variant == BASE && ((op == 17 && (p[1] == 4467 || p[1] == 4465)) ||
                                (op == 16 && (p[2] == 4462 || p[2] == 4460)))) continue;
        if (variant == FC2 && op == 71 && n == 3 && p[2] == 42) {
            uint32_t precise[] = {4 << 16 | 71, p[1], 40, 0};
            assert(fwrite(precise, 4, 4, f) == 4);
        } else assert(fwrite(p, 4, n, f) == n);
    }
    assert(!fclose(f));
}

static uint64_t id = 100;
static const VkShaderMeta *check(const char *name, const uint32_t *code, size_t n, int flags)
{
    const VkShaderMeta *m = vk_spv_compile(code, n, ++id);
    assert(m && m == vk_spv_find(id) && m->words[0] == 0x07230203);
    assert(m->major == ((code[0] >> 8) & 255) && m->minor == (code[0] & 255) && m->flags == flags);
    for (int v = RAW; v <= FC2; v++) save(m, name, v);
    return m;
}
#define CHECK(a,flags) check(#a, a, LEN(a), flags)
#define REJECT(...) do { const uint32_t a[] = {__VA_ARGS__}; assert(!vk_spv_compile(a, LEN(a), ++id)); } while (0)

/* Exceed both the old 96 definitions and the 64 captured multiply components. */
static void limits(void)
{
    uint32_t code[1024] = {VS20, DCL(0,V,0), OP(81,5), D(C,0,15), 0, 0, 0x3f800000, 0x3f800000};
    size_t n = 10;
    for (unsigned j = 1; j < 128; j++) {
        const uint32_t def[] = {OP(81,5), D(C,j,15), 0x3f000000, 0x3f000000, 0x3f000000, 0x3f000000};
        memcpy(code + n, def, sizeof def);
        n += LEN(def);
    }
    const uint32_t init[] = {OP(1,2), D(R,0,15), X(C,0)};
    memcpy(code + n, init, sizeof init);
    n += LEN(init);
    for (int j = 0; j < 20; j++) {
        const uint32_t pair[] = {OP(5,3), D(R,1,15), S(R,0), S(C,126),
                                 OP(2,3), D(R,0,15), S(R,1), S(C,127)};
        memcpy(code + n, pair, sizeof pair);
        n += LEN(pair);
    }
    const uint32_t end[] = {OP(1,2), D(TEX,0,15), S(C,0), OP(1,2), D(TEX,5,15), S(R,0),
                            OP(1,2), D(COLOR,0,15), S(R,0), OP(1,2), D(RAST,0,15), S(V,0), END};
    memcpy(code + n, end, sizeof end);
    const VkShaderMeta *m = check("vs_limits", code, n + LEN(end), 0);
    assert(!m->cmax && m->ndef == 128 && m->defs[127].reg == 127);
    int fmas = 0;
    for (uint32_t j = 5; j < m->nwords; j += m->words[j] >> 16)
        if ((m->words[j] & 65535) == 12 && m->words[j + 4] == 50) fmas++;
    assert(fmas == 80);
}

int main(void)
{
    const VkShaderMeta *m = CHECK(vs_math, 0);
    assert(m->inputs == ((1u << 12) | (1u << 3) | 1u) && m->cmax == 256);
    assert(m->ndef == 1 && m->defs[0].reg == 120 && m->defs[0].v[1] == 0xbf800000);
    m = CHECK(vs_relative, VK_SH_RELATIVE);
    assert(m->inputs == 5 && m->cmax == VK_VS_CONSTS && m->ndef == 1 && m->defs[0].reg == 200);
    m = CHECK(vs_dst, 0);
    assert(m->inputs == 1 && m->cmax == 5);
    m = CHECK(ps_math, VK_SH_PIXEL | VK_SH_DEPTH | VK_SH_KILL);
    assert(m->cmax == 32 && !m->samplers && m->ndef == 1 && m->defs[0].v[0] == 0x40000000);
    m = CHECK(ps_tex, VK_SH_PIXEL | VK_SH_KILL);
    assert(m->samplers == 0x89 && m->kinds == (1 | (2 << 6) | (3 << 14)) && !m->proj);
    m = CHECK(ps_flow, VK_SH_PIXEL);
    assert(!m->ndef && m->cmax == 4);
    m = CHECK(ps14_reflect, VK_SH_PIXEL);
    assert(m->samplers == 0x19 && !m->proj && !m->kinds && m->cmax == 1);
    m = CHECK(ps14_proj, VK_SH_PIXEL);
    assert(m->samplers == 0x25 && !m->proj && m->ndef == 1);
    m = CHECK(ps14_rest, VK_SH_PIXEL | VK_SH_DEPTH | VK_SH_KILL);
    assert(m->samplers == 0x3);
    REJECT(PS14V, 66, D(R,0,15), END);                      /* texld with no source, from t6, to t0 */
    REJECT(PS14V, 66, D(R,0,15), S(T,6), END);
    REJECT(PS14V, 66, D(T,0,15), S(T,0), END);
    REJECT(PS14V, 89, D(R,4,3), S(R,2), S(R,1), END);       /* bem past stage 3 */
    REJECT(0xffff0103u, 0xfffd, END);                       /* phase before 1.4 */
    limits();
    REJECT(PS20, OP(81,5), D(C,1,15), 0, 1);
    REJECT(VS20, OP(31,1), 0x80000000, END);
    REJECT(VS20, OP(1,2), D(R,0,15), S(C,1) | 0x2000, END);
    REJECT(VS20, OP(1,3), D(R,0,15), S(C,1) | 0x2000, S(15,0), END);
    REJECT(VS20, OP(1,2), D(R,0,15) | 0x2000, S(C,0), END);
    REJECT(VS20, OP(1,2), D(R,0,15), S(C,256), END);
    REJECT(VS20, DCL(0,V,0), DCL(0,V,1), OP(2,3), D(RAST,0,15), S(V,0), S(V,1), END);
    REJECT(VS20, OP(47,2), D(B,0,15), 1, OP(47,2), D(B,0,15), 0, END);
    REJECT(VS20, OP(47,2), D(B,0,15), 1, OP(40,1), S(B,0), OP(43,0), END);
    REJECT(PS20, OP(66,3), D(R,0,15), S(T,0), S(SAM,0), END);
    REJECT(PS20, SAMPLER(1,0), END);
    REJECT(PS20, SAMPLER(2,8), END);
    REJECT(PS20, OP(1,2), D(OC,1,15), S(R,0), END);
    REJECT(PS20, OP(1,2) | (1 << 28), D(OC,0,15), S(R,0), END);
    REJECT(VS20, OP(38,1), X(I,0), OP(39,0), END);
    REJECT(VS20, CTRL(41,2,1), X(C,1), X(C,0), END);
    REJECT(VS20, OP(39,0), END);
    REJECT(PS20, 0x0004fffe, END);
    REJECT(PS20, OP(0,0));
    return 0;
}
