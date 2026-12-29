/* spvfile DIR N [hold]: the saved shaders read, shaders 0..N-1 asked for, "read R compiled C" printed;
   hold: then waits for its standard input to close (run.sh). */
#include "../../../runtime/vk9/vk_spv.c"
int main(int argc, char **argv)
{
    if (argc < 3) return 2;
    snprintf(user_dir, sizeof user_dir, "%s", argv[1]);
    vk_spv_load();
    int had = nreg_e, n = atoi(argv[2]);
    for (int i = 0; i < n; i++) {           /* ps_2_0; def c0, i, 0, 0, 0; mov oC0, c0 */
        float v = (float)i;
        uint32_t code[] = {0xffff0200, 0x05000051, 0xa00f0000, 0, 0, 0, 0, 0x02000001, 0x800f0800, 0xa0e40000, 0x0000ffff};
        memcpy(&code[3], &v, 4);
        const VkShaderMeta *m = vk_spv_compile(code, sizeof code / 4, 1000u + (uint64_t)i);
        if (!m || m->words[0] != 0x07230203 || m->ndef != 1 || memcmp(m->defs[0].v, &v, 4)) { printf("shader %d is wrong\n", i); return 1; }
    }
    printf("read %d compiled %d\n", had, nreg_e - had);
    fflush(stdout);
    if (argc > 3) while (getchar() != EOF) {}
    return 0;
}
