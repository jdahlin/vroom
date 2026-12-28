/*
 * array-variable-alignment.cpp: an array variable of 16 bytes or more has an address that is a multiple of 16 on
 * x86-64 and WebAssembly, as clang's (Skia reads one written through such a buffer).  One smaller, a class around
 * one, or one that asks for another alignment does not get it.
 */
/* cxx-run-requires: os=emscripten */
char global[100];
static char internal[16];
struct Around {
    char odd;
    char bytes[20];
};
static_assert(alignof(Around) == 1 && sizeof(Around) == 21);
static_assert(__alignof__(global) == __alignof__(char[100]));

__attribute__((noinline)) unsigned long rest(const void *p)
{
    return __builtin_bit_cast(__UINTPTR_TYPE__, p) % 16;
}

int main()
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
