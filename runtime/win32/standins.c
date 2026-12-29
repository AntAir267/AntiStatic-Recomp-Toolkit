/* Windows functions a game imports but seldom needs, each answering as Windows does when the thing
   isn't there: no debug symbols (DBGHELP), no MIDI, mixer or WINMM joystick (sound goes through
   DirectSound, controllers through DirectInput and XInput), no clipboard, drag and drop, tray icon,
   console, crypto provider, other processes or file mappings. All are defaults: a port's own
   definition replaces any of them (Stranglehold's DBGHELP, TDOR3's mixer).
   From the Vampire: Bloodlines port's stand-ins (drafts by DeepSeek V4.1 Flash reviewed there),
   rewritten for the toolkit; where a draft cleared output a failing Windows call leaves alone (a
   VARIANT changed in place, a struct's size field), the toolkit's leaves it. */
#include <stdlib.h>
#include <string.h>
#include "runtime.h"

#define ERROR_ACCESS_DENIED 5
#define ERROR_INVALID_HANDLE 6
#define ERROR_NOT_SUPPORTED 50
#define ERROR_FILE_NOT_FOUND 2
#define ERROR_NO_MORE_ITEMS 259
#define ERROR_MOD_NOT_FOUND 126
#define E_NOTIMPL 0x80004001u
#define E_OUTOFMEMORY 0x8007000eu
#define MMSYSERR_BADDEVICEID 2
#define MMSYSERR_INVALHANDLE 5
#define MMSYSERR_NODRIVER 6
#define MMSYSERR_INVALPARAM 11
#define JOYERR_PARMS 165
#define JOYERR_UNPLUGGED 167

static uint32_t fail(uint32_t err) { set_last_error(err); return 0; }

/* ------------------------------------------------------------------ ADVAPI32 */
/* no crypto provider (Python seeds its random another way) */
API_WEAK(ADVAPI32, CryptAcquireContextA, 5) { if (ARG(0)) W32(ARG(0), 0); return fail(ERROR_NOT_SUPPORTED); }
API_WEAK(ADVAPI32, CryptGenRandom, 3) { return fail(ERROR_INVALID_HANDLE); }
API_WEAK(ADVAPI32, CryptReleaseContext, 2) { return 1; }
API_WEAK(ADVAPI32, RegEnumKeyExW, 8) { return ERROR_NO_MORE_ITEMS; }
API_WEAK(ADVAPI32, RegQueryInfoKeyW, 12) { return ERROR_FILE_NOT_FOUND; }
API_WEAK(ADVAPI32, RegQueryValueA, 4) { return ERROR_FILE_NOT_FOUND; }

/* ------------------------------------------------------------------ DBGHELP: no symbols */
API_WEAK(DBGHELP, SymInitialize, 3) { return fail(ERROR_NOT_SUPPORTED); }
API_WEAK(DBGHELP, SymSetOptions, 1) { return ARG(0); }
API_WEAK(DBGHELP, SymSetSearchPath, 2) { return 1; }
API_WEAK(DBGHELP, SymGetSearchPath, 3) { if (ARG(1) && ARG(2)) W8(ARG(1), 0); return 1; }
API_WEAK(DBGHELP, StackWalk64, 9) { return 0; }                     /* (the end of the stack) */
API_WEAK(DBGHELP, SymFunctionTableAccess64, 3) { return 0; }
API_WEAK(DBGHELP, SymGetModuleBase64, 3) { c->edx = 0; return 0; }  /* (a DWORD64) */
API_WEAK(DBGHELP, SymGetModuleInfo64, 4) { return fail(ERROR_MOD_NOT_FOUND); }
API_WEAK(DBGHELP, SymFromAddr, 5) { return fail(487); }              /* ERROR_INVALID_ADDRESS */
API_WEAK(DBGHELP, SymGetLineFromAddr64, 5) { return fail(487); }

/* ------------------------------------------------------------------ GDI32 (fonts the game draws itself) */
API_WEAK(GDI32, ExtTextOutW, 8) { return 0; }
API_WEAK(GDI32, GetCharABCWidthsA, 4) { return 0; }
API_WEAK(GDI32, GetCharABCWidthsW, 4) { return 0; }
API_WEAK(GDI32, GetGlyphOutlineA, 7) { return 0xffffffffu; }        /* GDI_ERROR */
API_WEAK(GDI32, Polyline, 3) { return 0; }

/* ------------------------------------------------------------------ KERNEL32 */
API_WEAK(KERNEL32, FatalAppExitA, 2)
{
    const char *msg = gstr(ARG(1));
    fatal("FatalAppExitA: %s", msg ? msg : "");
}
API_WEAK(KERNEL32, GetLargestConsoleWindowSize, 1) { return fail(ERROR_INVALID_HANDLE); }   /* COORD {0, 0} */
API_WEAK(KERNEL32, ReadConsoleOutputCharacterA, 5) { if (ARG(4)) W32(ARG(4), 0); return fail(ERROR_INVALID_HANDLE); }
API_WEAK(KERNEL32, WriteConsoleInputA, 4) { if (ARG(3)) W32(ARG(3), 0); return fail(ERROR_INVALID_HANDLE); }
API_WEAK(KERNEL32, GetProcessTimes, 5) { return fail(ERROR_INVALID_HANDLE); }
API_WEAK(KERNEL32, GetThreadTimes, 5) { return fail(ERROR_NOT_SUPPORTED); }
API_WEAK(KERNEL32, GetThreadSelectorEntry, 3) { return fail(ERROR_NOT_SUPPORTED); }
API_WEAK(KERNEL32, OpenProcess, 3) { return fail(ERROR_ACCESS_DENIED); }
API_WEAK(KERNEL32, VirtualQueryEx, 4) { return fail(ERROR_ACCESS_DENIED); }
API_WEAK(KERNEL32, CreateFileMappingW, 6) { return fail(ERROR_NOT_SUPPORTED); }
API_WEAK(KERNEL32, MapViewOfFileEx, 6) { return fail(ERROR_NOT_SUPPORTED); }
API_WEAK(KERNEL32, FlushViewOfFile, 2) { return 1; }
/* win.ini: never there, so the default */
API_WEAK(KERNEL32, GetProfileStringA, 5)
{
    const char *def = gstr(ARG(2));
    uint32_t cap = ARG(4), n = def ? (uint32_t)strlen(def) : 0;
    if (!ARG(3) || !cap)
        return 0;
    if (n >= cap)
        n = cap - 1;
    memcpy(gptr(ARG(3)), def ? def : "", n);
    W8(ARG(3) + n, 0);
    return n;
}
/* %NAME% replaced by the variable's value (kernel32x.c); an unknown one stays as it is. For the caller to free. */
char *env_get(const char *name);
static char *env_expand(const char *s)
{
    size_t cap = strlen(s) + 1, n = 0;
    char *out = malloc(cap);
    while (*s) {
        const char *e = *s == '%' ? strchr(s + 1, '%') : NULL, *put = s;
        size_t len = 1, take = 1;
        char *v = NULL;
        if (e && e > s + 1) {
            char *name = strndup(s + 1, (size_t)(e - s - 1));
            v = env_get(name);
            free(name);
            if (v) put = v, len = strlen(v), take = (size_t)(e - s + 1);
        }
        out = realloc(out, cap += len);
        memcpy(out + n, put, len);
        n += len;
        s += take;
        free(v);
    }
    out[n] = 0;
    return out;
}
/* the size needed, NUL included; written when it fits */
API_WEAK(KERNEL32, ExpandEnvironmentStringsA, 3)
{
    if (!ARG(0)) return 0;
    char *x = env_expand(gstr(ARG(0)));
    uint32_t n = (uint32_t)strlen(x) + 1;
    if (ARG(1) && n <= ARG(2)) memcpy(gptr(ARG(1)), x, n);
    free(x);
    return n;
}
API_WEAK(KERNEL32, ExpandEnvironmentStringsW, 3)
{
    if (!ARG(0)) return 0;
    uint32_t len = 0;
    while (R16(ARG(0) + 2 * len)) len++;
    char *in = malloc(4 * (size_t)len + 1), *x = env_expand(gwstr(ARG(0), in, 4 * (size_t)len + 1));
    uint32_t n = (uint32_t)strlen(x) + 1;
    if (strcmp(x, in)) {
        if (ARG(1) && n <= ARG(2)) gwput(ARG(1), x, n);
    } else {                                    /* nothing to replace: its own characters, whatever they are */
        n = len + 1;
        if (ARG(1) && n <= ARG(2)) memmove(gptr(ARG(1)), gptr(ARG(0)), 2 * n);
    }
    free(x);
    free(in);
    return n;
}
/* a mutex by its name: never found (CreateMutex doesn't keep names here), so the program makes its own */
API_WEAK(KERNEL32, OpenMutexA, 3)
{
    LOG(LOG_THREAD, "OpenMutexA(%s): not found", gstr(ARG(2)) ? gstr(ARG(2)) : "(none)");
    set_last_error(2);
    return 0;
}

/* ------------------------------------------------------------------ OLE32, OLEAUT32, RPCRT4, SHELL32 */
API_WEAK(OLE32, RegisterDragDrop, 2) { return E_NOTIMPL; }
API_WEAK(OLE32, RevokeDragDrop, 1) { return 0x80040100u; }          /* DRAGDROP_E_NOTREGISTERED */
/* ReleaseStgMedium(STGMEDIUM *{tymed, handle, pUnkForRelease}): what it holds freed or released as
   Wine's ole32 does: a stream's or storage's interface always; memory only with no pUnkForRelease (its
   owner frees it on its Release); a file's name always, the file itself deleted only with no
   pUnkForRelease. Then pUnkForRelease's Release and TYMED_NULL. GDI handles and metafiles are never
   made here. */
API_WEAK(OLE32, ReleaseStgMedium, 1)
{
    uint32_t m = ARG(0);
    if (!m)
        return 0;
    uint32_t tymed = R32(m), h = R32(m + 4), unk = R32(m + 8);
    if (h && (tymed == 4 || tymed == 8))                  /* TYMED_ISTREAM, TYMED_ISTORAGE: Release */
        guest_call(c, R32(R32(h) + 8), 1, h);
    else if (h && !unk && tymed == 1)                     /* TYMED_HGLOBAL */
        heap_free(process_heap, h);
    else if (h && tymed == 2) {                           /* TYMED_FILE: its name (CoTaskMemAlloc'd) */
        if (!unk) {
            char name[1024];
            runtime_delete_file(gwstr(h, name, sizeof name));
        }
        heap_free(process_heap, h);
    }
    if (unk)
        guest_call(c, R32(R32(unk) + 8), 1, unk);
    W32(m, 0);
    W32(m + 4, 0);
    W32(m + 8, 0);
    return 0;
}
API_WEAK(OLEAUT32, 12, 4) { return E_NOTIMPL; }                       /* VariantChangeType */
API_WEAK(OLEAUT32, 201, 2) { return 0; }                              /* SetErrorInfo: dropped */
API_WEAK(OLEAUT32, 202, 1) { if (ARG(0)) W32(ARG(0), 0); return E_OUTOFMEMORY; }   /* CreateErrorInfo */
/* a version 4 UUID, counted (unique within the run; the same in every run) */
API_WEAK(RPCRT4, UuidCreate, 1)
{
    static uint32_t next = 1;
    W32(ARG(0), next++);
    W32(ARG(0) + 4, 0x40000000u);                                     /* Data3: version 4 */
    W32(ARG(0) + 8, 0x80u);                                           /* Data4: the RFC 4122 variant */
    W32(ARG(0) + 12, 0);
    return 0;                                                         /* RPC_S_OK */
}
API_WEAK(SHELL32, Shell_NotifyIconA, 2) { return 0; }

/* ------------------------------------------------------------------ SHLWAPI */
/* PathRemoveFileSpecA: "C:\a\b.txt" -> "C:\a", "C:\a.txt" -> "C:\", "\a" -> "\", "\\server" -> "\\";
   TRUE if it removed anything. '/' counts as a separator too (paths a port builds on Linux). */
API_WEAK(SHLWAPI, PathRemoveFileSpecA, 1)
{
    char *p = ARG(0) ? gptr(ARG(0)) : NULL;
    if (!p || !*p)
        return 0;
    size_t len = strlen(p), sep = len;
    while (sep > 0 && p[sep - 1] != '\\' && p[sep - 1] != '/')
        sep--;
    if (sep == 0) {                                  /* no separator: "C:a" keeps "C:", else nothing */
        if (len > 2 && p[1] == ':') { p[2] = 0; return 1; }
        if (len <= 2 && p[1] == ':') return 0;
        p[0] = 0;
        return 1;
    }
    size_t cut = sep - 1;                            /* the last separator */
    if (cut == 1 && p[0] == '\\' && p[1] == '\\')    /* "\\server": the UNC start kept */
        cut = 2;
    else if (cut == 0 || (cut == 2 && p[1] == ':'))   /* a root: kept */
        cut++;
    if (cut >= len)
        return 0;
    p[cut] = 0;
    return 1;
}

/* ------------------------------------------------------------------ USER32 */
API_WEAK(USER32, OpenClipboard, 1) { return fail(ERROR_ACCESS_DENIED); }
API_WEAK(USER32, CloseClipboard, 0) { return 0; }
API_WEAK(USER32, EmptyClipboard, 0) { return 0; }
API_WEAK(USER32, GetClipboardData, 1) { return 0; }
API_WEAK(USER32, SetClipboardData, 2) { return 0; }
API_WEAK(USER32, CreateIconIndirect, 1) { return 0; }
API_WEAK(USER32, FlashWindow, 2) { return 0; }
/* no other programs' windows to enumerate (Bloodlines looks for another copy of itself) */
API_WEAK(USER32, EnumWindows, 2) { return 1; }

/* ------------------------------------------------------------------ WINMM: no MIDI, mixer or joystick */
API_WEAK(WINMM, PlaySoundA, 3) { return 0; }
API_WEAK(WINMM, auxGetVolume, 2) { return MMSYSERR_BADDEVICEID; }
API_WEAK(WINMM, waveOutGetID, 2) { return MMSYSERR_INVALHANDLE; }
API_WEAK(WINMM, joyGetNumDevs, 0) { return 0; }
API_WEAK(WINMM, joyGetDevCapsA, 3) { return ARG(1) ? (ARG(0) > 15 ? MMSYSERR_NODRIVER : JOYERR_UNPLUGGED) : JOYERR_PARMS; }
API_WEAK(WINMM, joyGetPosEx, 2) { return ARG(1) ? (ARG(0) > 15 ? MMSYSERR_NODRIVER : JOYERR_UNPLUGGED) : JOYERR_PARMS; }
API_WEAK(WINMM, midiOutOpen, 5) { if (ARG(0)) W32(ARG(0), 0); return MMSYSERR_BADDEVICEID; }
API_WEAK(WINMM, midiOutClose, 1) { return MMSYSERR_INVALHANDLE; }
API_WEAK(WINMM, midiOutReset, 1) { return MMSYSERR_INVALHANDLE; }
API_WEAK(WINMM, midiOutShortMsg, 2) { return MMSYSERR_INVALHANDLE; }
API_WEAK(WINMM, midiOutLongMsg, 3) { return MMSYSERR_INVALHANDLE; }
API_WEAK(WINMM, midiOutPrepareHeader, 3) { return MMSYSERR_INVALHANDLE; }
API_WEAK(WINMM, midiOutUnprepareHeader, 3) { return MMSYSERR_INVALHANDLE; }
API_WEAK(WINMM, mixerGetNumDevs, 0) { return 0; }
API_WEAK(WINMM, mixerOpen, 5) { if (ARG(0)) W32(ARG(0), 0); return MMSYSERR_BADDEVICEID; }
API_WEAK(WINMM, mixerClose, 1) { return MMSYSERR_INVALHANDLE; }
API_WEAK(WINMM, mixerGetDevCapsA, 3) { return MMSYSERR_BADDEVICEID; }
API_WEAK(WINMM, mixerGetLineInfoA, 3) { return ARG(1) ? MMSYSERR_INVALHANDLE : MMSYSERR_INVALPARAM; }
API_WEAK(WINMM, mixerGetLineControlsA, 3) { return ARG(1) ? MMSYSERR_INVALHANDLE : MMSYSERR_INVALPARAM; }
API_WEAK(WINMM, mixerGetControlDetailsA, 3) { return ARG(1) ? MMSYSERR_INVALHANDLE : MMSYSERR_INVALPARAM; }
API_WEAK(WINMM, mixerSetControlDetails, 3) { return ARG(1) ? MMSYSERR_INVALHANDLE : MMSYSERR_INVALPARAM; }
