/* cxx-run-requires: cpu=x86_64, feature=sse4.2, os!=windows */
/* cxx-run-flags: -msse4.2 */
/* [ext:clang_builtin_functions]: the __builtin_ia32_ functions by each way
   they are made: operators, shuffles, shifts, string compares, general
   instructions and the back end's code (the output is clang's) */
extern "C" int printf(const char *, ...);
typedef unsigned long long u;
typedef char c16 __attribute__((vector_size(16)));
typedef short s8 __attribute__((vector_size(16)));
typedef int v4 __attribute__((vector_size(16)));
typedef long long l2 __attribute__((vector_size(16)));
typedef float f4 __attribute__((vector_size(16)));
typedef double d2 __attribute__((vector_size(16)));
template <class T> __attribute__((noinline)) void show(const char *n, T v)
{
    printf("%s:", n);
    for (unsigned i = 0; i < sizeof(T) / sizeof(v[0]); i++)
        printf(" %g", (double)v[i]);
    printf("\n");
}
volatile int three = 3;
int main()
{
    printf("%x %x %x %llx\n", __builtin_ia32_crc32qi(1, 200),
           __builtin_ia32_crc32hi(1, 60000), __builtin_ia32_crc32si(1, ~0u),
           (u)__builtin_ia32_crc32di(1, ~0ull));
    char ta[17] = "hello world 123", tb[17] = "lo wxyz";
    c16 a, b;
    __builtin_memcpy(&a, ta, 16);
    __builtin_memcpy(&b, tb, 16);
    c16 k = {3, 2, 1, 0, -1, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
    show("shufb", __builtin_ia32_pshufb128(a, k));
    show("blend", __builtin_ia32_pblendvb128(a, b, k));
    printf("%d %d %d\n", __builtin_ia32_pmovmskb128(k),
           __builtin_ia32_pcmpistri128(a, b, 12),
           __builtin_ia32_pcmpestri128(a, 5, b, 3, 12));
    show("istrm", __builtin_ia32_pcmpistrm128(a, b, 0x40));
    printf("%d%d%d%d%d\n", __builtin_ia32_pcmpistria128(a, b, 0),
           __builtin_ia32_pcmpistric128(a, b, 0),
           __builtin_ia32_pcmpistrio128(a, b, 0),
           __builtin_ia32_pcmpistris128(a, b, 0),
           __builtin_ia32_pcmpistriz128(a, b, 0));
    s8 h = {1, -2, 3, -4, 30000, 6, 7, 8};
    v4 v = {1, -2, 3, -4};
    l2 l = {-5, 6};
    f4 f = {1.5f, -2.5f, 3e10f, 4};
    d2 d = {1.5, -7e10};
    int n = three;
    show("psllwi", __builtin_ia32_psllwi128(h, 2));
    show("psllwi", __builtin_ia32_psllwi128(h, n));
    show("psrawi", __builtin_ia32_psrawi128(h, 200));
    show("psradi", __builtin_ia32_psradi128(v, n));
    show("psrlqi", __builtin_ia32_psrlqi128(l, 1));
    show("pslldi", __builtin_ia32_pslldi128(v, 1));
    show("psrldi", __builtin_ia32_psrldi128(v, n));
    show("pshufd", __builtin_ia32_pshufd(v, 0x1b));
    show("pshuflw", __builtin_ia32_pshuflw(h, 0x1b));
    show("pshufhw", __builtin_ia32_pshufhw(h, 0x1b));
    show("shufps", __builtin_ia32_shufps(f, f, 0x4e));
    show("bs", (c16)__builtin_ia32_pslldqi128_byteshift(l, 3));
    show("bs", (c16)__builtin_ia32_psrldqi128_byteshift(l, 3));
    show("cvt", __builtin_ia32_cvttps2dq(f));
    show("cvtd", __builtin_ia32_cvttpd2dq(d));
    show("max", __builtin_ia32_maxps(f, (f4){2, 2, 2, 2}));
    show("min", __builtin_ia32_minps(f, (f4){2, 2, 2, 2}));
    show("nle", __builtin_ia32_cmpnleps(f, (f4){2, 2, 2, 2}));
    printf("%d %d %d\n", __builtin_ia32_vec_ext_v8hi(h, 3),
           __builtin_ia32_vec_ext_v16qi(a, 4),
           __builtin_ia32_vec_ext_v4si(v, 1));
    show("set", __builtin_ia32_vec_set_v8hi(h, 77, 3));
    show("mul", __builtin_ia32_pmulhw128(h, h));
    show("mad", __builtin_ia32_pmaddwd128(h, h));
    show("sad", __builtin_ia32_psadbw128(a, b));
    show("pack", __builtin_ia32_packsswb128(h, h));
    show("avgs", __builtin_ia32_pmaddubsw128(a, b));
    /* (an approximation, whose bits differ between CPUs: in hundredths) */
    f4 hundredths = __builtin_ia32_rsqrtps((f4){1, 4, 9, 16}) * 100 + 0.5f;
    show("rsqrt", __builtin_ia32_cvttps2dq(hundredths));
    show("cmp", (l2)__builtin_ia32_cmppd(d, d, 0));
    show("round", __builtin_ia32_roundps(f, 1));
    printf("%d %d\n", __builtin_ia32_ptestz128(l, l),
           __builtin_ia32_comieq((f4){1}, (f4){1}));
    show("dp", __builtin_ia32_dpps(f, f, 0x7f));
    show("rcp", __builtin_ia32_haddps((f4){1, 4, 9, 16}, f));
    __builtin_ia32_pause();
    __builtin_ia32_lfence();
    __builtin_ia32_mfence();
    printf("%d\n", __builtin_ia32_rdtsc() != 0);
    unsigned aux;
    printf("%d\n", __builtin_ia32_rdtscp(&aux) != 0);
}
