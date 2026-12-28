/* vcc-requires: os=emscripten */
/* __externref_t, clang's WebAssembly reference to a value of the host's: passed,
 * returned, kept in locals and chosen between; no memory holds one.  Null is
 * the only one a program can make by itself, so what this checks is that each
 * module is valid, and the numbers passed beside the references. */
__attribute__((noinline)) static __externref_t null_reference(void)
{
    return __builtin_wasm_ref_null_extern();
}

__attribute__((noinline)) static int second(int a, __externref_t x, double b,
                                            __externref_t y)
{
    return a + (int)b + 8 * __builtin_wasm_ref_is_null_extern(x) +
           16 * __builtin_wasm_ref_is_null_extern(y);
}

__attribute__((noinline)) static __externref_t choose(int which)
{
    __externref_t chosen =
        which ? null_reference() : __builtin_wasm_ref_null_extern();
    __externref_t kept = chosen;

    for (int i = 0; i < which; i++) {
        kept = chosen;
        chosen = null_reference();
    }
    if (which > 3)
        return kept;
    return chosen;
}

int main(void)
{
    int (*volatile pointer)(int, __externref_t, double, __externref_t) = second;

    if (!__builtin_wasm_ref_is_null_extern(choose(0)) ||
        !__builtin_wasm_ref_is_null_extern(choose(5)))
        return 1;
    if (second(1, choose(2), 3.0, choose(4)) != 28)
        return 2;
    if (pointer(2, null_reference(), 3.0, choose(1)) != 29)
        return 3;
    return 0;
}
