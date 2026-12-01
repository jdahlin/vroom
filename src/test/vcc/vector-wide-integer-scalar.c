/* Integer vectors of 32 and 64 bytes with a scalar operand (and a shift by a
 * scalar) against the same operation lane by lane; they run on a CPU with
 * AVX-512 */
#ifdef __x86_64__
#define TARGET __attribute__((target("avx512f,avx512bw,avx512vl,avx512dq")))
#else
#define TARGET
#endif
#define CASE(NAME, T, BYTES)                                                   \
    typedef T NAME##_t __attribute__((vector_size(BYTES)));                    \
    enum { NAME##_n = BYTES / sizeof(T) };                                     \
    __attribute__((noinline)) TARGET NAME##_t NAME##_and(NAME##_t a, T s)      \
    {                                                                          \
        return a & s;                                                          \
    }                                                                          \
    __attribute__((noinline)) TARGET NAME##_t NAME##_or(T s, NAME##_t a)       \
    {                                                                          \
        return s | a;                                                          \
    }                                                                          \
    __attribute__((noinline)) TARGET NAME##_t NAME##_add(NAME##_t a, T s)      \
    {                                                                          \
        return a + s;                                                          \
    }                                                                          \
    __attribute__((noinline)) TARGET NAME##_t NAME##_rsub(T s, NAME##_t a)     \
    {                                                                          \
        return s - a;                                                          \
    }                                                                          \
    __attribute__((noinline)) TARGET NAME##_t NAME##_shl(NAME##_t a, int n)    \
    {                                                                          \
        return a << n;                                                         \
    }                                                                          \
    __attribute__((noinline)) TARGET NAME##_t NAME##_shr(NAME##_t a, int n)    \
    {                                                                          \
        return a >> n;                                                         \
    }                                                                          \
    TARGET static int NAME##_check(void)                                       \
    {                                                                          \
        NAME##_t a;                                                            \
        T s = (T)0x5a5a5a5a5a5a5a5aull;                                        \
        for (int i = 0; i < NAME##_n; i++)                                     \
            a[i] = (T)(0x1234567890abcdefull * (i + 1));                       \
        NAME##_t p = NAME##_and(a, s), q = NAME##_or(s, a),                    \
                 r = NAME##_add(a, s), u = NAME##_rsub(s, a),                  \
                 v = NAME##_shl(a, 3), w = NAME##_shr(a, 5);                   \
        for (int i = 0; i < NAME##_n; i++)                                     \
            if (p[i] != (T)(a[i] & s) || q[i] != (T)(s | a[i]) ||              \
                r[i] != (T)(a[i] + s) || u[i] != (T)(s - a[i]) ||              \
                v[i] != (T)(a[i] << 3) || w[i] != (T)(a[i] >> 5))              \
                return 1;                                                      \
        return 0;                                                              \
    }
CASE(u16x16, unsigned short, 32)
CASE(i32x8, int, 32)
CASE(u32x16, unsigned, 64)
CASE(u64x4, unsigned long long, 32)
CASE(u64x8, unsigned long long, 64)
CASE(u16x32, unsigned short, 64)
int main(void)
{
#ifdef __x86_64__
    __builtin_cpu_init();
    if (!__builtin_cpu_supports("avx512f") || !__builtin_cpu_supports("avx512bw") ||
        !__builtin_cpu_supports("avx512vl") || !__builtin_cpu_supports("avx512dq"))
        return 0;
#endif
    return u16x16_check() | i32x8_check() | u32x16_check() | u64x4_check() |
           u64x8_check() | u16x32_check();
}
