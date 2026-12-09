// [ext:clang_builtin_functions] __builtin_cpu_supports and __builtin_cpu_is
// (x86-64; elsewhere nothing to check)
/* cxx-run-vflags: -fvir-cxx=only */
#ifdef __x86_64__
__attribute__((noinline)) int query()
{
    __builtin_cpu_init();
    return __builtin_cpu_supports("sse2") + 2 * __builtin_cpu_supports("avx2") +
           4 * __builtin_cpu_is("intel") + 8 * __builtin_cpu_is("amd");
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
