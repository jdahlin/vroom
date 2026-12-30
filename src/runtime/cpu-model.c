/*
 * __cpu_model, __cpu_features2 and __cpu_indicator_init: what code that
 * asks __builtin_cpu_supports reads (the layout the front ends' table,
 * include/frontend/cplusplus/c/cpu-supports.h, indexes: four words in __cpu_model,
 * the last of them features; three words in __cpu_features2).  Filled from
 * CPUID (Intel SDM vol. 2, CPUID; AMD APM vol. 3, CPUID) and XCR0: a feature
 * whose registers the operating system does not save is not there.
 * TODO: #2214 the type and the subtype, which __builtin_cpu_is asks for, are
 * not set: only its vendors are answered.
 */
#include "runtime-internal.h"

void __vccrt_cpuid(unsigned leaf, unsigned subleaf, unsigned out[4]);
unsigned long long __vccrt_xgetbv0(void);

struct cpu_model {
    unsigned vendor, type, subtype, features;
};
struct cpu_model __cpu_model;
unsigned __cpu_features2[3];

/* the leaves with features */
enum { LEAF1, LEAF7, LEAF7_1, LEAF13_1, LEAF20, LEAF25, AMD1, AMD8, LEAVES };
static const struct {
    unsigned leaf, subleaf;
} leaves[LEAVES] = {{1, 0},  {7, 0},  {7, 1},           {13, 1},
                    {20, 0}, {25, 0}, {0x80000001u, 0}, {0x80000008u, 0}};
enum { EAX, EBX, ECX, EDX };

/* the registers a feature needs saved: XCR0's bits (SDM vol. 1, 13.3) */
enum { ANY, AVX, AVX512, AMX, STATES };
static const unsigned state_bits[STATES] = {0, 0x6, 0xe6, 0x60000};

/* bit `bit` of word `word` (0: __cpu_model's, 1 to 3: __cpu_features2's) */
static const struct {
    unsigned char word, bit, leaf, reg, from, state;
} features[] = {
    {0, 0, LEAF1, EDX, 15, ANY},     /* cmov */
    {0, 1, LEAF1, EDX, 23, ANY},     /* mmx */
    {0, 2, LEAF1, ECX, 23, ANY},     /* popcnt */
    {0, 3, LEAF1, EDX, 25, ANY},     /* sse */
    {0, 4, LEAF1, EDX, 26, ANY},     /* sse2 */
    {0, 5, LEAF1, ECX, 0, ANY},      /* sse3 */
    {0, 6, LEAF1, ECX, 9, ANY},      /* ssse3 */
    {0, 7, LEAF1, ECX, 19, ANY},     /* sse4.1 */
    {0, 8, LEAF1, ECX, 20, ANY},     /* sse4.2 */
    {0, 9, LEAF1, ECX, 28, AVX},     /* avx */
    {0, 10, LEAF7, EBX, 5, AVX},     /* avx2 */
    {0, 11, AMD1, ECX, 6, ANY},      /* sse4a */
    {0, 12, AMD1, ECX, 16, AVX},     /* fma4 */
    {0, 13, AMD1, ECX, 11, AVX},     /* xop */
    {0, 14, LEAF1, ECX, 12, AVX},    /* fma */
    {0, 15, LEAF7, EBX, 16, AVX512}, /* avx512f */
    {0, 16, LEAF7, EBX, 3, ANY},     /* bmi */
    {0, 17, LEAF7, EBX, 8, ANY},     /* bmi2 */
    {0, 18, LEAF1, ECX, 25, ANY},    /* aes */
    {0, 19, LEAF1, ECX, 1, ANY},     /* pclmul */
    {0, 20, LEAF7, EBX, 31, AVX512}, /* avx512vl */
    {0, 21, LEAF7, EBX, 30, AVX512}, /* avx512bw */
    {0, 22, LEAF7, EBX, 17, AVX512}, /* avx512dq */
    {0, 23, LEAF7, EBX, 28, AVX512}, /* avx512cd */
    {0, 26, LEAF7, ECX, 1, AVX512},  /* avx512vbmi */
    {0, 27, LEAF7, EBX, 21, AVX512}, /* avx512ifma */
    {0, 30, LEAF7, ECX, 14, AVX512}, /* avx512vpopcntdq */
    {0, 31, LEAF7, ECX, 6, AVX512},  /* avx512vbmi2 */
    {1, 0, LEAF7, ECX, 8, ANY},      /* gfni */
    {1, 1, LEAF7, ECX, 10, AVX},     /* vpclmulqdq */
    {1, 2, LEAF7, ECX, 11, AVX512},  /* avx512vnni */
    {1, 3, LEAF7, ECX, 12, AVX512},  /* avx512bitalg */
    {1, 4, LEAF7_1, EAX, 5, AVX512}, /* avx512bf16 */
    {1, 5, LEAF7, EDX, 8, AVX512},   /* avx512vp2intersect */
    {1, 8, LEAF7, EBX, 19, ANY},     /* adx */
    {1, 10, LEAF7, ECX, 25, ANY},    /* cldemote */
    {1, 11, LEAF7, EBX, 23, ANY},    /* clflushopt */
    {1, 12, LEAF7, EBX, 24, ANY},    /* clwb */
    {1, 13, AMD8, EBX, 0, ANY},      /* clzero */
    {1, 16, LEAF7, ECX, 29, ANY},    /* enqcmd */
    {1, 17, LEAF1, ECX, 29, AVX},    /* f16c */
    {1, 18, LEAF7, EBX, 0, ANY},     /* fsgsbase */
    {1, 24, AMD1, ECX, 15, ANY},     /* lwp */
    {1, 25, AMD1, ECX, 5, ANY},      /* lzcnt */
    {1, 26, LEAF1, ECX, 22, ANY},    /* movbe */
    {1, 27, LEAF7, ECX, 28, ANY},    /* movdir64b */
    {1, 28, LEAF7, ECX, 27, ANY},    /* movdiri */
    {1, 29, AMD1, ECX, 29, ANY},     /* mwaitx */
    {1, 31, LEAF7, EDX, 18, ANY},    /* pconfig */
    {2, 0, LEAF7, ECX, 4, ANY},      /* pku (the system has turned it on) */
    {2, 2, AMD1, ECX, 8, ANY},       /* prfchw */
    {2, 3, LEAF20, EBX, 4, ANY},     /* ptwrite */
    {2, 4, LEAF7, ECX, 22, ANY},     /* rdpid */
    {2, 5, LEAF1, ECX, 30, ANY},     /* rdrnd */
    {2, 6, LEAF7, EBX, 18, ANY},     /* rdseed */
    {2, 7, LEAF7, EBX, 11, ANY},     /* rtm */
    {2, 8, LEAF7, EDX, 14, ANY},     /* serialize */
    {2, 9, LEAF7, EBX, 2, ANY},      /* sgx */
    {2, 10, LEAF7, EBX, 29, ANY},    /* sha */
    {2, 11, LEAF7, ECX, 7, ANY},     /* shstk */
    {2, 12, AMD1, ECX, 21, ANY},     /* tbm */
    {2, 13, LEAF7, EDX, 16, ANY},    /* tsxldtrk */
    {2, 14, LEAF7, ECX, 9, AVX},     /* vaes */
    {2, 15, LEAF7, ECX, 5, ANY},     /* waitpkg */
    {2, 16, AMD8, EBX, 9, ANY},      /* wbnoinvd */
    {2, 17, LEAF1, ECX, 26, ANY},    /* xsave */
    {2, 18, LEAF13_1, EAX, 1, ANY},  /* xsavec */
    {2, 19, LEAF13_1, EAX, 0, ANY},  /* xsaveopt */
    {2, 20, LEAF13_1, EAX, 3, ANY},  /* xsaves */
    {2, 21, LEAF7, EDX, 24, AMX},    /* amx-tile */
    {2, 22, LEAF7, EDX, 25, AMX},    /* amx-int8 */
    {2, 23, LEAF7, EDX, 22, AMX},    /* amx-bf16 */
    {2, 24, LEAF7, EDX, 5, ANY},     /* uintr */
    {2, 25, LEAF7_1, EAX, 22, ANY},  /* hreset */
    {2, 26, LEAF7, ECX, 23, ANY},    /* kl */
    {2, 28, LEAF25, EBX, 2, ANY},    /* widekl */
    {2, 29, LEAF7_1, EAX, 4, AVX},   /* avxvnni */
    {2, 30, LEAF7, EDX, 23, AVX512}, /* avx512fp16 */
};

/* the x86-64 psABI's levels (3.1.1): what each adds, by the words' bits */
#define BIT(n) (1u << (n))
#define V2 (BIT(2) | BIT(3) | BIT(4) | BIT(5) | BIT(6) | BIT(7) | BIT(8))
#define V3 (BIT(9) | BIT(10) | BIT(14) | BIT(16) | BIT(17))
#define V3_1 (BIT(17) | BIT(25) | BIT(26))
#define V4 (BIT(15) | BIT(20) | BIT(21) | BIT(22) | BIT(23))

void __cpu_indicator_init(void)
{
    unsigned found[LEAVES][4], words[4] = {0, 0, 0, 0};
    unsigned vendor[4], extended[4], i, k;
    unsigned long long saved = 0;

    if (__cpu_model.features)
        return;
    __vccrt_cpuid(0, 0, vendor);
    __vccrt_cpuid(0x80000000u, 0, extended);
    for (i = 0; i < LEAVES; i++) {
        unsigned last = leaves[i].leaf >> 31 ? extended[0] : vendor[0];
        for (k = 0; k < 4; k++)
            found[i][k] = 0;
        if (leaves[i].leaf <= last)
            __vccrt_cpuid(leaves[i].leaf, leaves[i].subleaf, found[i]);
    }
    if (found[LEAF1][ECX] & BIT(27)) /* the system uses XSAVE */
        saved = __vccrt_xgetbv0();
    for (i = 0; i < sizeof features / sizeof features[0]; i++) {
        unsigned needs = state_bits[features[i].state];
        if ((saved & needs) == needs &&
            (found[features[i].leaf][features[i].reg] & BIT(features[i].from)))
            words[features[i].word] |= BIT(features[i].bit);
    }
    /* (v2 has cmpxchg16b and lahf too, which have no bit of their own) */
    words[2] |= BIT(31);
    if ((words[0] & V2) == V2 && (found[LEAF1][ECX] & BIT(13)) &&
        (found[AMD1][ECX] & BIT(0))) {
        words[3] |= BIT(0);
        if ((words[0] & V3) == V3 && (words[1] & V3_1) == V3_1) {
            words[3] |= BIT(1);
            if ((words[0] & V4) == V4)
                words[3] |= BIT(2);
        }
    }
    /* ebx, edx, ecx: "GenuineIntel", "AuthenticAMD" (1 and 2, as the table's) */
    if (vendor[EBX] == 0x756e6547u && vendor[EDX] == 0x49656e69u &&
        vendor[ECX] == 0x6c65746eu)
        __cpu_model.vendor = 1;
    if (vendor[EBX] == 0x68747541u && vendor[EDX] == 0x69746e65u &&
        vendor[ECX] == 0x444d4163u)
        __cpu_model.vendor = 2;
    __cpu_features2[0] = words[1];
    __cpu_features2[1] = words[2];
    __cpu_features2[2] = words[3];
    __cpu_model.features = words[0] | 1u;
}

/* (before the constructors of the program, which may ask) */
#if defined(_WIN32)
__attribute__((constructor)) static void cpu_model_start(void)
#else
__attribute__((constructor(101))) static void cpu_model_start(void)
#endif
{
    __cpu_indicator_init();
}
