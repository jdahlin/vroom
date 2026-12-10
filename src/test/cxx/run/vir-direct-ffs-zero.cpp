// [ext:clang_builtin_functions] __builtin_ffs, ffsl and ffsll, zero included, at every level
extern "C" int printf(const char *, ...);
__attribute__((noinline)) static int f(int x) { return __builtin_ffs(x); }
__attribute__((noinline)) static int g(long x) { return __builtin_ffsl(x); }
__attribute__((noinline)) static int h(long long x) { return __builtin_ffsll(x); }
int main()
{
    printf("%d %d %d %d %d %d\n", f(0), f(1), f(-2147483647 - 1), g(0), g(96),
           h(-1LL << 63));
}
