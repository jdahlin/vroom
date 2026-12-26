/* clang's integer elementwise builtins and reduce_mul on 16-byte vectors (lane by lane), and
   the same and the floating ones on one scalar */
int printf(const char *, ...);
typedef int v4 __attribute__((vector_size(16)));
typedef unsigned char v16 __attribute__((vector_size(16)));
typedef long long v2 __attribute__((vector_size(16)));
__attribute__((noinline)) void p(const char *s, v4 x) { printf("%s %d %d %d %d\n", s, x[0], x[1], x[2], x[3]); }
typedef float f4 __attribute__((vector_size(16)));
typedef double d2 __attribute__((vector_size(16)));
#ifdef __x86_64__
__attribute__((target("fma")))
#endif
__attribute__((noinline)) void fused(d2 a, d2 b, float f)
{
    d2 r = __builtin_elementwise_fma(a, a, b);
    printf("fma %a %a %g %g\n", __builtin_elementwise_fma(a[0], a[0], -1.0), r[0], r[1],
           __builtin_elementwise_fma(f, f, f));
}
int main(void)
{
    v4 a = {0, 1, -1, 0x12345678}, b = {7, -3, 99, 5}, c = {0, 1, 33, -2};
    p("pop", __builtin_elementwise_popcount(a));
    p("rev", __builtin_elementwise_bitreverse(a));
    p("clz", __builtin_elementwise_clzg(a, b));
    p("ctz", __builtin_elementwise_ctzg(a, b));
    p("fshl", __builtin_elementwise_fshl(a, b, c));
    p("fshr", __builtin_elementwise_fshr(a, b, c));
    printf("mul %d\n", __builtin_reduce_mul(b));
    v16 q = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 255};
    v16 r = __builtin_elementwise_bitreverse(q);
    printf("b %d %d %d\n", r[0], r[15], __builtin_reduce_mul(q));
    v2 l = {3, -5};
    printf("l %lld %lld\n", __builtin_reduce_mul(l), __builtin_elementwise_popcount(l)[1]);
    volatile unsigned char uc = 0x11, zero = 0;
    volatile unsigned u = 0x80000001u, by = 33;
    printf("scalar %d %d %d %d\n", __builtin_elementwise_popcount(uc),
           __builtin_elementwise_bitreverse(uc), __builtin_elementwise_clzg(uc, zero),
           __builtin_elementwise_ctzg(zero, uc));
    printf("scalar %u %u %u\n", __builtin_elementwise_bitreverse(u),
           __builtin_elementwise_fshl(u, by, by), __builtin_elementwise_fshr(u, by, by));
    volatile float f = 2.25f;
    volatile double d = 1 + 0x1p-52;
    f4 fv = {1, 4, 9, 2.25f};
    d2 dv = {d, 3}, minus = {-1, 1};
    fv = __builtin_elementwise_sqrt(fv);
    printf("sqrt %g %g %g %g %g\n", __builtin_elementwise_sqrt(f), fv[0], fv[1], fv[2], fv[3]);
    fused(dv, minus, f);
    return 0;
}
