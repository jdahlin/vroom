/* cpu_supports(name) for the tests that run wide-vector code only where the
 * CPU has it: CPUID and XGETBV (vcc has no libgcc's __cpu_indicator_init on
 * Windows).  Names: avx2, f16c, avx512f, avx512bw, avx512vl, avx512dq. */
#ifndef X86_CPU_H
#define X86_CPU_H
#ifdef __x86_64__
static void cpu_id(unsigned leaf, unsigned sub, unsigned *a, unsigned *b,
                   unsigned *c, unsigned *d)
{
    __asm__("cpuid" : "=a"(*a), "=b"(*b), "=c"(*c), "=d"(*d) : "a"(leaf), "c"(sub));
}
static int cpu_supports(const char *name)
{
    unsigned a, b, c, d, xlow = 0, xhigh;
    unsigned b7 = 0, c1 = 0;
    int avx_os = 0, zmm_os = 0;

    cpu_id(0, 0, &a, &b, &c, &d);
    if (a < 7)
        return 0;
    cpu_id(1, 0, &a, &b, &c1, &d);
    if (!(c1 & (1u << 27)))
        return 0; /* no OSXSAVE */
    __asm__("xgetbv" : "=a"(xlow), "=d"(xhigh) : "c"(0));
    avx_os = (xlow & 6) == 6;
    zmm_os = (xlow & 0xe6) == 0xe6;
    cpu_id(7, 0, &a, &b7, &c, &d);
    if (!__builtin_strcmp(name, "avx2"))
        return avx_os && (b7 & (1u << 5));
    if (!__builtin_strcmp(name, "f16c"))
        return avx_os && (c1 & (1u << 29));
    if (!zmm_os)
        return 0;
    if (!__builtin_strcmp(name, "avx512f"))
        return (b7 & (1u << 16)) != 0;
    if (!__builtin_strcmp(name, "avx512dq"))
        return (b7 & (1u << 17)) != 0;
    if (!__builtin_strcmp(name, "avx512bw"))
        return (b7 & (1u << 30)) != 0;
    if (!__builtin_strcmp(name, "avx512vl"))
        return (b7 & (1u << 31)) != 0;
    return 0;
}
#endif
#endif
