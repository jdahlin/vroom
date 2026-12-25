/* The tile builtins of <immintrin.h> (AMX), whose operands name a tile register by a constant: compiled, as few CPUs
   and no kernel by default run them */
int printf(const char *, ...);
#ifdef __x86_64__
#include <immintrin.h>
__attribute__((noinline, target("amx-tile,amx-int8"))) void multiply(const void *from, void *to, long stride)
{
    char config[64] = {1};
    _tile_loadconfig(config);
    _tile_zero(3);
    _tile_loadd(1, from, stride);
    _tile_loadd(2, from, stride * 2);
    _tile_dpbssd(3, 1, 2);
    _tile_stored(3, to, stride);
    _tile_release();
}
int main(int argc, char **argv)
{
    if (argc > 100)
        multiply(argv[0], argv[1], argc);
    printf("ok\n");
    return 0;
}
#else
int main(void)
{
    printf("ok\n");
    return 0;
}
#endif
