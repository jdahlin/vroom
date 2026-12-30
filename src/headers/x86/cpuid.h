/* vcc's <cpuid.h>: the CPUID instruction, and the feature bits it gives (Intel's Software Developer's
   Manual, volume 2).  On Windows __cpuid is a function of the system's <intrin.h>, so none is defined here.
   __cpuidex is not here either: programs define their own where <intrin.h> is missing. */
#ifndef VCC_X86_CPUID_H
#define VCC_X86_CPUID_H

#define __cpuid_count(leaf, count, a, b, c, d)                                 \
    __asm__ __volatile__("cpuid"                                               \
                         : "=a"(a), "=b"(b), "=c"(c), "=d"(d)                  \
                         : "0"(leaf), "2"(count))
#ifndef _WIN32
#define __cpuid(leaf, a, b, c, d) __cpuid_count(leaf, 0, a, b, c, d)
#endif

/* leaf 1, ecx */
#define bit_SSE3 0x00000001
#define bit_PCLMUL 0x00000002
#define bit_PCLMULQDQ 0x00000002
#define bit_MONITOR 0x00000008
#define bit_SSSE3 0x00000200
#define bit_FMA 0x00001000
#define bit_CMPXCHG16B 0x00002000
#define bit_SSE4_1 0x00080000
#define bit_SSE41 0x00080000
#define bit_SSE4_2 0x00100000
#define bit_SSE42 0x00100000
#define bit_MOVBE 0x00400000
#define bit_POPCNT 0x00800000
#define bit_AES 0x02000000
#define bit_AESNI 0x02000000
#define bit_XSAVE 0x04000000
#define bit_OSXSAVE 0x08000000
#define bit_AVX 0x10000000
#define bit_F16C 0x20000000
#define bit_RDRND 0x40000000

/* leaf 1, edx */
#define bit_CMPXCHG8B 0x00000100
#define bit_CMOV 0x00008000
#define bit_MMX 0x00800000
#define bit_FXSAVE 0x01000000
#define bit_FXSR 0x01000000
#define bit_SSE 0x02000000
#define bit_SSE2 0x04000000

/* leaf 7, ebx */
#define bit_FSGSBASE 0x00000001
#define bit_BMI 0x00000008
#define bit_AVX2 0x00000020
#define bit_BMI2 0x00000100
#define bit_ENH_MOVSB 0x00000200
#define bit_RTM 0x00000800
#define bit_AVX512F 0x00010000
#define bit_AVX512DQ 0x00020000
#define bit_RDSEED 0x00040000
#define bit_ADX 0x00080000
#define bit_AVX512IFMA 0x00200000
#define bit_CLFLUSHOPT 0x00800000
#define bit_CLWB 0x01000000
#define bit_AVX512PF 0x04000000
#define bit_AVX512ER 0x08000000
#define bit_AVX512CD 0x10000000
#define bit_SHA 0x20000000
#define bit_AVX512BW 0x40000000
#define bit_AVX512VL 0x80000000

/* leaf 7, ecx */
#define bit_AVX512VBMI 0x00000002
#define bit_PKU 0x00000008
#define bit_WAITPKG 0x00000020
#define bit_AVX512VBMI2 0x00000040
#define bit_GFNI 0x00000100
#define bit_VAES 0x00000200
#define bit_VPCLMULQDQ 0x00000400
#define bit_AVX512VNNI 0x00000800
#define bit_AVX512BITALG 0x00001000
#define bit_AVX512VPOPCNTDQ 0x00004000
#define bit_RDPID 0x00400000

/* leaf 0x80000001, ecx */
#define bit_LAHF_LM 0x00000001
#define bit_ABM 0x00000020
#define bit_LZCNT 0x00000020
#define bit_SSE4a 0x00000040
#define bit_PRFCHW 0x00000100
#define bit_XOP 0x00000800
#define bit_FMA4 0x00010000
#define bit_TBM 0x00200000

/* leaf 0x80000001, edx */
#define bit_RDTSCP 0x08000000
#define bit_LM 0x20000000

/* leaf 0: the maker, as text in ebx, edx and ecx */
#define signature_INTEL_ebx 0x756e6547
#define signature_INTEL_edx 0x49656e69
#define signature_INTEL_ecx 0x6c65746e
#define signature_AMD_ebx 0x68747541
#define signature_AMD_edx 0x69746e65
#define signature_AMD_ecx 0x444d4163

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
