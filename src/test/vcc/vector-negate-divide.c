/* Float vectors negated, and unsigned integer vectors divided by a power of
 * two (a shift), at 16, 32 and 64 bytes; the wide ones run on a CPU with
 * AVX-512 */
#ifdef __x86_64__
#define TARGET __attribute__((target("avx512f,avx512bw,avx512vl,avx512dq")))
#else
#define TARGET
#endif
#define CASE(NAME, F, U, N, FT, UT)                                            \
    typedef FT NAME##_f __attribute__((vector_size(N * sizeof(FT))));          \
    typedef UT NAME##_u __attribute__((vector_size(N * sizeof(UT))));          \
    __attribute__((noinline)) TARGET NAME##_f NAME##_neg(NAME##_f a)           \
    {                                                                          \
        return -a;                                                             \
    }                                                                          \
    __attribute__((noinline)) TARGET NAME##_u NAME##_div(NAME##_u a)           \
    {                                                                          \
        return a / 256;                                                        \
    }                                                                          \
    __attribute__((noinline)) TARGET NAME##_u NAME##_div2(NAME##_u a)          \
    {                                                                          \
        return a / 2;                                                          \
    }                                                                          \
    TARGET static int NAME##_check(void)                                       \
    {                                                                          \
        NAME##_f a;                                                            \
        NAME##_u b;                                                            \
        for (int i = 0; i < N; i++) {                                          \
            a[i] = (FT)(i - 3) * (FT)1.5;                                      \
            b[i] = (UT)(0xfedcba9876543210ull >> (i * 3));                     \
        }                                                                      \
        NAME##_f n = NAME##_neg(a);                                            \
        NAME##_u d = NAME##_div(b), h = NAME##_div2(b);                        \
        for (int i = 0; i < N; i++)                                            \
            if (n[i] != -a[i] || d[i] != (UT)(b[i] / 256) ||                   \
                h[i] != (UT)(b[i] / 2))                                        \
                return 1;                                                      \
        return 0;                                                              \
    }
CASE(v4, 0, 0, 4, float, unsigned)
CASE(v8, 0, 0, 8, float, unsigned)
CASE(v16, 0, 0, 16, float, unsigned)
CASE(w2, 0, 0, 2, double, unsigned long long)
CASE(w8, 0, 0, 8, double, unsigned long long)
CASE(h16, 0, 0, 16, float, unsigned short)
int main(void)
{
    int bad = v4_check() | w2_check();
#ifdef __x86_64__
    __builtin_cpu_init();
    if (!__builtin_cpu_supports("avx512f") || !__builtin_cpu_supports("avx512bw") ||
        !__builtin_cpu_supports("avx512vl") || !__builtin_cpu_supports("avx512dq"))
        return bad;
#endif
    return bad | v8_check() | v16_check() | w8_check() | h16_check();
}
