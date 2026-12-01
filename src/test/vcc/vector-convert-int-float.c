/* __builtin_convertvector between signed dwords and floats at 16, 32 and 64
 * bytes against the lane-by-lane conversion; the wide ones run on a CPU with
 * AVX-512 */
typedef float f4 __attribute__((vector_size(16)));
typedef int i4 __attribute__((vector_size(16)));
typedef float f8 __attribute__((vector_size(32)));
typedef int i8 __attribute__((vector_size(32)));
typedef float f16 __attribute__((vector_size(64)));
typedef int i16 __attribute__((vector_size(64)));
#ifdef __x86_64__
#define TARGET __attribute__((target("avx512f,avx512bw,avx512vl,avx512dq")))
#else
#define TARGET
#endif
#define CASE(NAME, F, I, N)                                                    \
    __attribute__((noinline)) TARGET F NAME##_to_f(I a)                        \
    {                                                                          \
        return __builtin_convertvector(a, F);                                  \
    }                                                                          \
    __attribute__((noinline)) TARGET I NAME##_to_i(F a)                        \
    {                                                                          \
        return __builtin_convertvector(a, I);                                  \
    }                                                                          \
    TARGET static int NAME##_check(void)                                       \
    {                                                                          \
        I a;                                                                   \
        F b;                                                                   \
        for (int i = 0; i < N; i++) {                                          \
            a[i] = i * 100003 - 700000;                                        \
            b[i] = (float)i * 77.75f - 500.5f;                                 \
        }                                                                      \
        F f = NAME##_to_f(a);                                                  \
        I j = NAME##_to_i(b);                                                  \
        for (int i = 0; i < N; i++)                                            \
            if (f[i] != (float)a[i] || j[i] != (int)b[i])                      \
                return 1;                                                      \
        return 0;                                                              \
    }
CASE(v4, f4, i4, 4)
CASE(v8, f8, i8, 8)
CASE(v16, f16, i16, 16)
int main(void)
{
    int bad = v4_check();
#ifdef __x86_64__
    __builtin_cpu_init();
    if (!__builtin_cpu_supports("avx512f") || !__builtin_cpu_supports("avx512bw") ||
        !__builtin_cpu_supports("avx512vl") || !__builtin_cpu_supports("avx512dq"))
        return bad;
#endif
    return bad | v8_check() | v16_check();
}
