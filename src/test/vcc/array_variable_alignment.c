/* vcc-requires: os=emscripten */
/*
 * array_variable_alignment.c: an array variable of 16 bytes or more has an address that is a multiple of 16 on
 * WebAssembly, as clang's (Skia reads one written through such a buffer).
 */
char global[100];
static char internal[16];

__attribute__((noinline)) unsigned long rest(const void *p)
{
    return (__UINTPTR_TYPE__)p % 16;
}

int main(void)
{
    char before = 1;
    char local[1024];
    char between = 2;
    char shorter[17];
    static char kept[33];
    if (rest(global) || rest(internal) || rest(local) || rest(shorter) || rest(kept))
        return 1;
    return rest(&before) + rest(&between) > 30;
}
