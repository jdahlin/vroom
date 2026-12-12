/* vcc's <cpuid.h> for Windows x64: what MinGW-w64's <intrin.h> includes after
   <x86intrin.h> (its __cpuid is mingw-w64's own, so none is defined here). */
#ifndef VCC_X86_CPUID_H
#define VCC_X86_CPUID_H

#define __cpuid_count(leaf, count, a, b, c, d)                                 \
    __asm__ __volatile__("cpuid"                                               \
                         : "=a"(a), "=b"(b), "=c"(c), "=d"(d)                  \
                         : "0"(leaf), "2"(count))

static __inline int __get_cpuid_max(unsigned int ext, unsigned int *sig)
{
    unsigned int eax, ebx, ecx, edx;

    __cpuid_count(ext, 0, eax, ebx, ecx, edx);
    if (sig)
        *sig = ebx;
    return (int)eax;
}

static __inline int __get_cpuid_count(unsigned int leaf, unsigned int count,
                                      unsigned int *eax, unsigned int *ebx,
                                      unsigned int *ecx, unsigned int *edx)
{
    unsigned int max = (unsigned int)__get_cpuid_max(leaf & 0x80000000, 0);

    if (max == 0 || max < leaf)
        return 0;
    __cpuid_count(leaf, count, *eax, *ebx, *ecx, *edx);
    return 1;
}

static __inline int __get_cpuid(unsigned int leaf, unsigned int *eax,
                                unsigned int *ebx, unsigned int *ecx,
                                unsigned int *edx)
{
    return __get_cpuid_count(leaf, 0, eax, ebx, ecx, edx);
}

#endif
