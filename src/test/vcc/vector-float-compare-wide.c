/* Float vector compares at 32 and 64 bytes (vcmpps/vcmppd; zmm through a mask
 * register), vector with vector and with a scalar, NaN included; they run on
 * a CPU with AVX-512 */
typedef float f8 __attribute__((vector_size(32)));
typedef float f16 __attribute__((vector_size(64)));
typedef double d4 __attribute__((vector_size(32)));
typedef double d8 __attribute__((vector_size(64)));
#ifdef __x86_64__
#define TARGET __attribute__((target("avx512f,avx512bw,avx512vl,avx512dq")))
#else
#define TARGET
#endif
#define CASE(NAME, V, I, T, N)                                                 \
    typedef I NAME##_m __attribute__((vector_size(N * sizeof(T))));            \
    __attribute__((noinline)) TARGET NAME##_m NAME##_lt(V a, V b) { return a < b; } \
    __attribute__((noinline)) TARGET NAME##_m NAME##_le(V a, V b) { return a <= b; } \
    __attribute__((noinline)) TARGET NAME##_m NAME##_gt(V a, V b) { return a > b; } \
    __attribute__((noinline)) TARGET NAME##_m NAME##_ge(V a, V b) { return a >= b; } \
    __attribute__((noinline)) TARGET NAME##_m NAME##_eq(V a, V b) { return a == b; } \
    __attribute__((noinline)) TARGET NAME##_m NAME##_ne(V a, V b) { return a != b; } \
    __attribute__((noinline)) TARGET NAME##_m NAME##_lts(V a, T s) { return a < s; } \
    __attribute__((noinline)) TARGET NAME##_m NAME##_ges(T s, V a) { return s >= a; } \
    TARGET static int NAME##_check(void)                                       \
    {                                                                          \
        V a, b;                                                                \
        T nan = (T)0.0 / (T)0.0, zero = 0;                                     \
        for (int i = 0; i < N; i++) {                                          \
            a[i] = (T)(i % 5) - (T)2;                                          \
            b[i] = (T)((i * 3) % 5) - (T)2;                                    \
        }                                                                      \
        a[1] = nan;                                                            \
        b[N - 1] = nan;                                                        \
        NAME##_m lt = NAME##_lt(a, b), le = NAME##_le(a, b), gt = NAME##_gt(a, b), \
                 ge = NAME##_ge(a, b), eq = NAME##_eq(a, b), ne = NAME##_ne(a, b), \
                 ls = NAME##_lts(a, (T)1), gs = NAME##_ges((T)1, a);          \
        (void)zero;                                                            \
        for (int i = 0; i < N; i++)                                            \
            if (lt[i] != -(a[i] < b[i]) || le[i] != -(a[i] <= b[i]) ||         \
                gt[i] != -(a[i] > b[i]) || ge[i] != -(a[i] >= b[i]) ||         \
                eq[i] != -(a[i] == b[i]) || ne[i] != -(a[i] != b[i]) ||        \
                ls[i] != -(a[i] < (T)1) || gs[i] != -((T)1 >= a[i]))           \
                return 1;                                                      \
        return 0;                                                              \
    }
CASE(f8, f8, int, float, 8)
CASE(f16, f16, int, float, 16)
CASE(d4, d4, long long, double, 4)
CASE(d8, d8, long long, double, 8)
int main(void)
{
#ifdef __x86_64__
    __builtin_cpu_init();
    if (!__builtin_cpu_supports("avx512f") || !__builtin_cpu_supports("avx512bw") ||
        !__builtin_cpu_supports("avx512vl") || !__builtin_cpu_supports("avx512dq"))
        return 0;
#endif
    return f8_check() | f16_check() | d4_check() | d8_check();
}
