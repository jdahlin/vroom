/* __builtin_convertvector to a narrower integer (truncation) at 64 bytes of
 * source and 128 (vpmovqw, vpmovqd, vpmovdw, vpmovdb, vpmovwb); AVX-512 only */
#ifdef __x86_64__
#define TARGET __attribute__((target("avx512f,avx512bw,avx512vl,avx512dq")))
#else
#define TARGET
#endif
typedef unsigned long long q8 __attribute__((vector_size(64)));
typedef unsigned d16 __attribute__((vector_size(64)));
typedef unsigned short w32 __attribute__((vector_size(64)));
typedef unsigned d8 __attribute__((vector_size(32)));
typedef unsigned short w8 __attribute__((vector_size(16)));
typedef unsigned short w16 __attribute__((vector_size(32)));
typedef unsigned char b16 __attribute__((vector_size(16)));
typedef unsigned char b32 __attribute__((vector_size(32)));
__attribute__((noinline)) TARGET d8 qd(q8 a) { return __builtin_convertvector(a, d8); }
__attribute__((noinline)) TARGET w8 qw(q8 a) { return __builtin_convertvector(a, w8); }
__attribute__((noinline)) TARGET w16 dw(d16 a) { return __builtin_convertvector(a, w16); }
__attribute__((noinline)) TARGET b16 db(d16 a) { return __builtin_convertvector(a, b16); }
__attribute__((noinline)) TARGET b32 wb(w32 a) { return __builtin_convertvector(a, b32); }
TARGET __attribute__((noinline)) static int check(void)
{
    q8 a;
    d16 b;
    w32 c;
    for (int i = 0; i < 8; i++)
        a[i] = 0x9e3779b97f4a7c15ull * (unsigned long long)(i + 1);
    for (int i = 0; i < 16; i++)
        b[i] = 0x9e3779b9u * (unsigned)(i + 1);
    for (int i = 0; i < 32; i++)
        c[i] = (unsigned short)(0x9e37u * (i + 1));
    d8 x = qd(a);
    w8 y = qw(a);
    w16 z = dw(b);
    b16 u = db(b);
    b32 v = wb(c);
    for (int i = 0; i < 8; i++)
        if (x[i] != (unsigned)a[i] || y[i] != (unsigned short)a[i])
            return 1;
    for (int i = 0; i < 16; i++)
        if (z[i] != (unsigned short)b[i] || u[i] != (unsigned char)b[i])
            return 2;
    for (int i = 0; i < 32; i++)
        if (v[i] != (unsigned char)c[i])
            return 3;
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
