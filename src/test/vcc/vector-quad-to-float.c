/* __builtin_convertvector from 64-bit integers to float and double (AVX512DQ's
 * vcvtqq2ps and friends), the top bit set, odd low bits; AVX-512 CPUs only */
#ifdef __x86_64__
#define TARGET __attribute__((target("avx512f,avx512bw,avx512vl,avx512dq")))
#else
#define TARGET
#endif
typedef unsigned long long u8 __attribute__((vector_size(64)));
typedef long long i8 __attribute__((vector_size(64)));
typedef float f8 __attribute__((vector_size(32)));
typedef double d8 __attribute__((vector_size(64)));
__attribute__((noinline)) TARGET f8 uf(u8 a) { return __builtin_convertvector(a, f8); }
__attribute__((noinline)) TARGET f8 sf(i8 a) { return __builtin_convertvector(a, f8); }
__attribute__((noinline)) TARGET d8 ud(u8 a) { return __builtin_convertvector(a, d8); }
__attribute__((noinline)) TARGET d8 sd(i8 a) { return __builtin_convertvector(a, d8); }
TARGET __attribute__((noinline)) static int check(void)
{
    unsigned long long v[8] = {0, 1, 0x8000000000000001ull, 0xffffffffffffffffull,
                               0x123456789abcdef1ull, 0x7fffffffffffffffull,
                               16777217ull, 0xc000000000000401ull};
    u8 a;
    i8 b;
    for (int i = 0; i < 8; i++)
        a[i] = v[i], b[i] = (long long)v[i];
    f8 x = uf(a), y = sf(b);
    d8 z = ud(a), w = sd(b);
    for (int i = 0; i < 8; i++)
        if (x[i] != (float)v[i] || y[i] != (float)(long long)v[i] ||
            z[i] != (double)v[i] || w[i] != (double)(long long)v[i])
            return 1;
    return 0;
}
int main(void)
{
#ifdef __x86_64__
    __builtin_cpu_init();
    if (!__builtin_cpu_supports("avx512f") || !__builtin_cpu_supports("avx512bw") ||
        !__builtin_cpu_supports("avx512vl") || !__builtin_cpu_supports("avx512dq"))
        return 0;
#endif
    return check();
}
