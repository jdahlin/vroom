/* A float or double vector with a scalar operand on either side, at 16, 32
 * and 64 bytes (a vector is only 32 or 64 bytes where the target has the
 * registers: the others stay lane by lane), against the same lane by lane; the x86-64 ones run on a CPU with AVX-512 */
typedef float f4 __attribute__((vector_size(16)));
typedef float f8 __attribute__((vector_size(32)));
typedef float f16 __attribute__((vector_size(64)));
typedef double d2 __attribute__((vector_size(16)));
typedef double d4 __attribute__((vector_size(32)));
#ifdef __x86_64__
#define TARGET __attribute__((target("avx512f,avx512bw,avx512vl,avx512dq")))
#else
#define TARGET
#endif
#define OPS(NAME, V, T, N)                                                     \
    __attribute__((noinline)) TARGET V NAME##_mul(V a, T s) { return a * s; }         \
    __attribute__((noinline)) TARGET V NAME##_add(T s, V a) { return s + a; }         \
    __attribute__((noinline)) TARGET V NAME##_sub(V a, T s) { return a - s; }         \
    __attribute__((noinline)) TARGET V NAME##_rsub(T s, V a) { return s - a; }        \
    __attribute__((noinline)) TARGET V NAME##_div(V a, T s) { return a / s; }         \
    __attribute__((noinline)) TARGET V NAME##_rdiv(T s, V a) { return s / a; }        \
    __attribute__((noinline)) TARGET int NAME##_check(void)                           \
    {                                                                          \
        V a;                                                                   \
        T s = (T)2.5;                                                          \
        for (int i = 0; i < N; i++)                                            \
            a[i] = (T)(i * 3 - 7) + (T)0.5;                                    \
        V m = NAME##_mul(a, s), p = NAME##_add(s, a), q = NAME##_sub(a, s),    \
          r = NAME##_rsub(s, a), d = NAME##_div(a, s), e = NAME##_rdiv(s, a);  \
        for (int i = 0; i < N; i++)                                            \
            if (m[i] != a[i] * s || p[i] != s + a[i] || q[i] != a[i] - s ||    \
                r[i] != s - a[i] || d[i] != a[i] / s || e[i] != s / a[i])      \
                return 1;                                                      \
        return 0;                                                              \
    }
OPS(f4, f4, float, 4)
OPS(f8, f8, float, 8)
OPS(f16, f16, float, 16)
OPS(d2, d2, double, 2)
OPS(d4, d4, double, 4)
int main(void)
{
#ifdef __x86_64__
    __builtin_cpu_init();
    if (!__builtin_cpu_supports("avx512f") || !__builtin_cpu_supports("avx512bw") ||
        !__builtin_cpu_supports("avx512vl") || !__builtin_cpu_supports("avx512dq"))
        return 0;
#endif
    return f4_check() | f8_check() | f16_check() | d2_check() | d4_check();
}
