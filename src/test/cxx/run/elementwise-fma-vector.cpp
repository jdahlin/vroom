/* [ext:clang_builtin_functions] __builtin_elementwise_fma of float and double
   vectors: a fused multiply-add per lane (x86-64 needs the fma feature: the target attribute) */
/* cxx-run-requires: os!=windows, feature=fma */
typedef float V4 __attribute__((vector_size(16)));
typedef double V2 __attribute__((vector_size(16)));
#ifdef __x86_64__
#define FMA_TARGET __attribute__((target("fma")))
#else
#define FMA_TARGET
#endif
extern "C" int printf(const char *, ...);
FMA_TARGET __attribute__((noinline)) V4 f(V4 a, V4 b, V4 c)
{
    return __builtin_elementwise_fma(a, b, c);
}
FMA_TARGET __attribute__((noinline)) V2 g(V2 a, V2 b, V2 c)
{
    return __builtin_elementwise_fma(a, b, c);
}
int main()
{
    V4 r = f((V4){1, 2, 3, 4}, (V4){5, 6, 7, 8}, (V4){1, 1, 1, 1});
    V2 q = g((V2){1.5, 2}, (V2){2, 4}, (V2){0.5, 0.25});
    printf("%g %g %g %g %g %g\n", r[0], r[1], r[2], r[3], q[0], q[1]);
    return 0;
}
