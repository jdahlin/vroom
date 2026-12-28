//% skip when=os:emscripten why=prints what only x86-64 has
// [ext:clang_builtin_functions] __builtin_cpu_supports and __builtin_cpu_is
// (x86-64; elsewhere nothing to check)
//% flags -fvir-cxx=only
#ifdef __x86_64__
__attribute__((noinline)) int query()
{
    __builtin_cpu_init();
    // avx2 and the vendor differ between hosts: only that each query is a
    // single answer (never two vendors at once) is checked.
    int avx2 = __builtin_cpu_supports("avx2");
    int vendor = __builtin_cpu_is("intel") + __builtin_cpu_is("amd");
    return __builtin_cpu_supports("sse2") + 2 * (avx2 >= 0) + 4 * (vendor <= 1);
}

extern "C" int printf(const char *, ...);
int main()
{
    printf("%d\n", query());
    return 0;
}
#else
int main()
{
    return 0;
}
#endif
