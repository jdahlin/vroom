// [ext:clang_builtin_functions] elementwise min and max of unsigned words in
// a vector wider than SSE's are unsigned
/* cxx-run-vflags: -fvir-cxx=only */
typedef unsigned short U16 __attribute__((vector_size(32)));
#ifdef __x86_64__
#define WIDE __attribute__((noinline, target("avx2")))
#else
#define WIDE __attribute__((noinline))
#endif

WIDE int check()
{
    volatile unsigned short high = 0x8000, one = 1;
    U16 a = {}, b = {};
    a[0] = high;
    b[0] = one;
    U16 low = __builtin_elementwise_min(a, b);
    U16 top = __builtin_elementwise_max(a, b);
    U16 sum = a + b;
    return low[0] == 1 && top[0] == 0x8000 && sum[0] == 0x8001;
}

int main()
{
#ifdef __x86_64__
    if (!__builtin_cpu_supports("avx2"))
        return 0;
#endif
    return !check();
}
