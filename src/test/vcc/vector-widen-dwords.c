/* __builtin_convertvector of dword vectors to qword vectors, signed and
 * unsigned, 16 to 64 bytes of source; the wide ones need AVX2 or AVX-512 */
#ifdef __x86_64__
#define TARGET __attribute__((target("avx512f,avx512bw,avx512vl,avx512dq")))
#else
#define TARGET
#endif
#define CASE(NAME, N)                                                          \
    typedef int NAME##_i __attribute__((vector_size(N * 4)));                  \
    typedef unsigned NAME##_u __attribute__((vector_size(N * 4)));             \
    typedef long long NAME##_l __attribute__((vector_size(N * 8)));            \
    typedef unsigned long long NAME##_ul __attribute__((vector_size(N * 8)));  \
    __attribute__((noinline)) TARGET NAME##_l NAME##_sx(NAME##_i a)            \
    {                                                                          \
        return __builtin_convertvector(a, NAME##_l);                           \
    }                                                                          \
    __attribute__((noinline)) TARGET NAME##_ul NAME##_zx(NAME##_u a)           \
    {                                                                          \
        return __builtin_convertvector(a, NAME##_ul);                          \
    }                                                                          \
    TARGET static int NAME##_check(void)                                       \
    {                                                                          \
        NAME##_i a;                                                            \
        NAME##_u b;                                                            \
        for (int i = 0; i < N; i++) {                                          \
            a[i] = (int)(0x9e3779b9u * (unsigned)(i + 1));                     \
            b[i] = 0x9e3779b9u * (unsigned)(i + 3);                            \
        }                                                                      \
        NAME##_l s = NAME##_sx(a);                                             \
        NAME##_ul z = NAME##_zx(b);                                            \
        for (int i = 0; i < N; i++)                                            \
            if (s[i] != (long long)a[i] || z[i] != (unsigned long long)b[i])   \
                return 1;                                                      \
        return 0;                                                              \
    }
CASE(w4, 4)
CASE(w8, 8)
CASE(w16, 16)
int main(void)
{
    int bad = w4_check();
#ifdef __x86_64__
    __builtin_cpu_init();
    if (!__builtin_cpu_supports("avx512f") || !__builtin_cpu_supports("avx512bw") ||
        !__builtin_cpu_supports("avx512vl") || !__builtin_cpu_supports("avx512dq"))
        return bad;
#endif
    return bad | w8_check() | w16_check();
}
