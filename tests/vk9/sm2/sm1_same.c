/* Shader model 1 through runtime/vk9/vk_spv.c: tests/vk9/sm2/run.sh builds this twice, with the compiler as
   it is and as v0.2.65 had it, and compares the words each writes (model 2 must leave model 1's output
   exactly as it was). Hand-written Direct3D 8-style bytecode, no game shaders: vertex shaders with
   declarations, matrices, a multiply-add pair, relative constants and the scalar instructions; pixel
   shaders 1.1-1.3 with tex, texcoord, texm3x2pad/tex, texkill, cnd, cmp, lrp, saturate and a co-issued pair.
   Each program's words go to <name>.words in the current folder; a program either compiler refuses is
   written as the word 0 and named on stderr. */
#include "vk_abi.h"
#include <stdio.h>
#include <stdlib.h>

#define LEN(a) (sizeof(a) / sizeof((a)[0]))
#define END 0xffffu
#define REG(t, n) (0x80000000u | (((t) & 7u) << 28) | (((t) & 24u) << 8) | (n))
#define D(t, n, m) (REG(t, n) | ((uint32_t)(m) << 16))
#define S(t, n) D(t, n, 0xe4)
#define X(t, n) D(t, n, 0x00)
#define WW(t, n) D(t, n, 0xff)
#define SAT (1u << 20)
#define NEG (1u << 24)
#define REL (1u << 13)
#define CO (1u << 30)
#define DCL(usage, index, n) 31, 0x80000000u | (usage) | ((index) << 16), D(V, n, 15)
#define DEF(n, a, b, c, d) 81, D(C, n, 15), a, b, c, d
enum { R, V, C, T, RAST, COLOR, TEX };

static const uint32_t vs_light[] = {
    0xfffe0101u, DCL(0, 0, 0), DCL(3, 0, 3), DCL(10, 0, 5), DCL(5, 0, 7),
    DEF(95, 0x3f800000, 0, 0x3f000000, 0xbf800000),
    20, D(RAST, 0, 15), S(V, 0), S(C, 0),                        /* m4x4 oPos, v0, c0 */
    8, D(R, 0, 1), S(V, 3), S(C, 4),                             /* dp3 r0.x, v3, c4 */
    11, D(R, 0, 1), X(R, 0), X(C, 95),                           /* max */
    5, D(R, 1, 15), S(V, 5), X(R, 0),                            /* mul r1, v5, r0.x */
    4, D(COLOR, 0, 15), S(R, 1), S(C, 5), S(C, 6),               /* mad oD0 */
    5, D(R, 2, 15), S(V, 0), S(C, 7),                            /* a mul whose one use is an add: fused */
    2, D(COLOR, 1, 15), S(R, 2), S(C, 8),
    1, D(T, 0, 1), X(V, 7),                                      /* mov a0.x, v7.x */
    1, D(TEX, 0, 15), S(C, 10) | REL,                            /* mov oT0, c[a0.x + 10] */
    1, D(TEX, 1, 3), S(V, 7),
    6, D(R, 3, 1), WW(V, 0),                                     /* rcp */
    7, D(R, 3, 2), X(R, 0),                                      /* rsq */
    14, D(R, 3, 4), X(R, 0),                                     /* exp */
    15, D(R, 3, 8), X(R, 0) | NEG,                               /* log of a negated source */
    16, D(R, 4, 15), S(R, 3),                                    /* lit */
    19, D(R, 5, 15), S(R, 4),                                    /* frc */
    12, D(R, 6, 15), S(R, 5), S(C, 9),                           /* slt */
    13, D(R, 7, 15), S(R, 5), S(C, 9),                           /* sge */
    10, D(R, 6, 15), S(R, 6), S(R, 7),                           /* min */
    9, D(TEX, 2, 15), S(R, 6), S(C, 11),                         /* dp4 */
    21, D(TEX, 3, 7), S(V, 0), S(C, 12),                         /* m4x3 */
    23, D(TEX, 4, 7), S(V, 3), S(C, 16),                         /* m3x3 */
    1, D(RAST, 1, 1), X(R, 0),                                   /* oFog */
    END
};

static const uint32_t vs_plain[] = {
    0xfffe0100u, DCL(0, 0, 0), DCL(5, 0, 1),
    9, D(RAST, 0, 1), S(V, 0), S(C, 0), 9, D(RAST, 0, 2), S(V, 0), S(C, 1),
    9, D(RAST, 0, 4), S(V, 0), S(C, 2), 9, D(RAST, 0, 8), S(V, 0), S(C, 3),
    1, D(TEX, 0, 15), S(V, 1), 1, D(COLOR, 0, 15), S(C, 4), END
};

static const uint32_t ps_11[] = {
    0xffff0101u, DEF(7, 0x3f000000, 0x3f000000, 0x3f000000, 0x3f800000),
    66, D(T, 0, 15), 66, D(T, 1, 15),                           /* tex t0, tex t1 */
    5, D(R, 0, 15), S(T, 0), S(V, 0),                           /* mul r0, t0, v0 */
    2, D(R, 0, 15), S(R, 0), S(C, 0),                           /* add */
    18, D(R, 1, 15), S(C, 1), S(T, 1), S(R, 0),                 /* lrp */
    5, D(R, 0, 7), S(R, 1), S(V, 1),                            /* mul r0.rgb ... */
    CO | 1, D(R, 0, 8), WW(T, 0),                               /* + mov r0.a (co-issued) */
    8, D(R, 1, 15) | SAT, S(T, 1), S(C, 7),                     /* dp3_sat */
    80, D(R, 0, 15), WW(R, 0), S(R, 1), S(R, 0),                /* cnd r0, r0.a, r1, r0 */
    END
};

static const uint32_t ps_12[] = {
    0xffff0102u, 64, D(T, 0, 7), 66, D(T, 1, 15),               /* texcoord t0, tex t1 */
    88, D(R, 0, 15), S(T, 0), S(T, 1), S(C, 0),                 /* cmp */
    4, D(R, 0, 15), S(R, 0), S(V, 0), S(C, 1) | NEG,            /* mad with a negated source */
    END
};

static const uint32_t ps_13[] = {
    0xffff0103u, 66, D(T, 0, 15),
    71, D(T, 1, 15), S(T, 0),                                   /* texm3x2pad t1, t0 */
    72, D(T, 2, 15), S(T, 0),                                   /* texm3x2tex t2, t0 */
    65, D(T, 3, 15),                                            /* texkill t3 */
    5, D(R, 0, 15), S(T, 2), S(V, 0), END
};

static void one(const char *name, const uint32_t *code, uint32_t n, uint64_t id)
{
    char path[64];
    snprintf(path, sizeof path, "%s.words", name);
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); return; }
    const VkShaderMeta *m = vk_spv_compile(code, n, id);
    if (!m) {
        uint32_t z = 0;
        fwrite(&z, 4, 1, f);
        fprintf(stderr, "%s: refused\n", name);
    } else {
        fwrite(m->words, 4, m->nwords, f);
        fwrite(&m->flags, 1, 1, f);
        fwrite(&m->inputs, 4, 1, f);
        fwrite(&m->samplers, 4, 1, f);
        fwrite(&m->kinds, 4, 1, f);
        fwrite(&m->proj, 4, 1, f);
        fwrite(&m->cmax, 4, 1, f);
        fwrite(&m->ndef, 4, 1, f);
        if (m->ndef)
            fwrite(m->defs, sizeof *m->defs, m->ndef, f);
    }
    if (ferror(f) | fclose(f)) {
        fprintf(stderr, "%s: write failed\n", path);
        exit(1);
    }
}

int main(void)
{
    one("vs_light", vs_light, LEN(vs_light), 1);
    one("vs_plain", vs_plain, LEN(vs_plain), 2);
    one("ps_11", ps_11, LEN(ps_11), 3);
    one("ps_12", ps_12, LEN(ps_12), 4);
    one("ps_13", ps_13, LEN(ps_13), 5);
    return 0;
}
