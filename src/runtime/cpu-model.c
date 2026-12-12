/*
 * __cpu_model, __cpu_features2 and __cpu_indicator_init: what code that
 * asks __builtin_cpu_supports reads (the layout the C front end's table,
 * include/frontend/c/cpu-supports.inc, indexes: four words in __cpu_model,
 * the last of them features; three words in __cpu_features2).  Filled from
 * CPUID (Intel SDM vol. 2, CPUID; AMD APM vol. 3, CPUID) and XCR0 (a vector
 * register state counts as supported only when the operating system saves it).
 * The features set here are the common ones; a feature this file does not
 * set reads as unsupported, which a caller answers with its portable code.
 */
#include "runtime-internal.h"

void __vccrt_cpuid(unsigned leaf, unsigned subleaf, unsigned out[4]);
unsigned long long __vccrt_xgetbv0(void);

struct cpu_model {
    unsigned vendor, type, subtype, features;
};
struct cpu_model __cpu_model;
unsigned __cpu_features2[3];

static void feature(unsigned *word, unsigned bit, unsigned reg, unsigned from)
{
    if (reg & (1u << from))
        *word |= 1u << bit;
}

void __cpu_indicator_init(void)
{
    unsigned r[4], maximum, m = 0, f0 = 0, f1 = 0, f2 = 0;
    if (__cpu_model.features)
        return;
    __vccrt_cpuid(0, 0, r);
    maximum = r[0];
    /* the vendor string is ebx, edx, ecx: "GenuineIntel", "AuthenticAMD" (1 and 2, as the table's) */
    if (r[1] == 0x756e6547u && r[3] == 0x49656e69u && r[2] == 0x6c65746eu)
        __cpu_model.vendor = 1;
    if (r[1] == 0x68747541u && r[3] == 0x69746e65u && r[2] == 0x444d4163u)
        __cpu_model.vendor = 2;
    if (maximum < 1)
        return;
    __vccrt_cpuid(1, 0, r);
    unsigned ecx1 = r[2], edx1 = r[3];
    feature(&m, 0, edx1, 15);   /* cmov */
    feature(&m, 1, edx1, 23);   /* mmx */
    feature(&m, 2, ecx1, 23);   /* popcnt */
    feature(&m, 3, edx1, 25);   /* sse */
    feature(&m, 4, edx1, 26);   /* sse2 */
    feature(&m, 5, ecx1, 0);    /* sse3 */
    feature(&m, 6, ecx1, 9);    /* ssse3 */
    feature(&m, 7, ecx1, 19);   /* sse4.1 */
    feature(&m, 8, ecx1, 20);   /* sse4.2 */
    feature(&m, 18, ecx1, 25);  /* aes */
    feature(&m, 19, ecx1, 1);   /* pclmul */
    feature(&f0, 26, ecx1, 22); /* movbe */
    feature(&f1, 5, ecx1, 30);  /* rdrnd */
    feature(&f1, 17, ecx1, 26); /* xsave */
    int xsave_os = (ecx1 & (1u << 27)) != 0;
    unsigned long long xcr0 = 0;
    if (xsave_os)
        xcr0 = __vccrt_xgetbv0();
    int avx_state = xsave_os && (xcr0 & 6) == 6;
    int avx512_state = avx_state && (xcr0 & 0xe0) == 0xe0;
    if (avx_state) {
        feature(&m, 9, ecx1, 28);   /* avx */
        feature(&m, 14, ecx1, 12);  /* fma */
        feature(&f0, 17, ecx1, 29); /* f16c */
    }
    if (maximum >= 7) {
        __vccrt_cpuid(7, 0, r);
        unsigned ebx7 = r[1], ecx7 = r[2];
        feature(&m, 16, ebx7, 3);   /* bmi */
        feature(&m, 17, ebx7, 8);   /* bmi2 */
        feature(&f0, 8, ebx7, 19);  /* adx */
        feature(&f1, 6, ebx7, 18);  /* rdseed */
        feature(&f1, 10, ebx7, 29); /* sha */
        if (avx_state) {
            feature(&m, 10, ebx7, 5);  /* avx2 */
            feature(&f1, 14, ecx7, 9); /* vaes */
        }
        if (avx512_state) {
            feature(&m, 15, ebx7, 16); /* avx512f */
            feature(&m, 20, ebx7, 31); /* avx512vl */
            feature(&m, 21, ebx7, 30); /* avx512bw */
            feature(&m, 22, ebx7, 17); /* avx512dq */
            feature(&m, 23, ebx7, 28); /* avx512cd */
        }
    }
    __vccrt_cpuid(0x80000000u, 0, r);
    if (r[0] >= 0x80000001u) {
        __vccrt_cpuid(0x80000001u, 0, r);
        feature(&f0, 25, r[2], 5); /* lzcnt */
    }
    /* the x86-64 levels: v1 always; v2: sse4.2 and popcnt; v3: avx2, bmi2, fma, f16c, lzcnt, movbe;
       v4: avx512 f, bw, cd, dq, vl */
    f1 |= 1u << 31;
    if ((m & 0x1fcu) == 0x1fcu) {
        f2 |= 1u << 0;
        unsigned v3 = (1u << 10) | (1u << 16) | (1u << 17) | (1u << 14);
        if ((m & v3) == v3 && (f0 & (1u << 17)) && (f0 & (1u << 25)) &&
            (f0 & (1u << 26))) {
            f2 |= 1u << 1;
            unsigned v4 =
                (1u << 15) | (1u << 20) | (1u << 21) | (1u << 22) | (1u << 23);
            if ((m & v4) == v4)
                f2 |= 1u << 2;
        }
    }
    __cpu_features2[0] = f0;
    __cpu_features2[1] = f1;
    __cpu_features2[2] = f2;
    __cpu_model.features = m | 1u;
}

#ifdef _WIN32
__attribute__((constructor)) static void cpu_model_start(void)
{
    __cpu_indicator_init();
}
#endif
