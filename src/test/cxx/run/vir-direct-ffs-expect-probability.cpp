// [ext:clang_builtin_functions] __builtin_ffs{,l,ll} (one more than the lowest
// set bit, 0 for 0) and __builtin_expect_with_probability (its first argument)
extern "C" int printf(const char *, ...);

__attribute__((noinline)) int f(int x) { return __builtin_ffs(x); }
__attribute__((noinline)) int fl(long x) { return __builtin_ffsl(x); }
__attribute__((noinline)) int fll(long long x) { return __builtin_ffsll(x); }
__attribute__((noinline)) long probable(long x)
{
    return __builtin_expect_with_probability(x * 3, 9, 0.75);
}

int main(int argc, char **)
{
    int zero = argc - 1;
    printf("%d %d %d %d %d %d %ld\n", f(zero), f(8), f(-2147483647 - 1),
           fl(1L << 40), fll(0), fll(0x30), probable(argc + 4));
}
