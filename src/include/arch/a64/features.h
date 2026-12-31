/*
 * features.h: arm64's architectures, processors and extensions: the names that
 * -march=, -mcpu= and -mtune= take, and which of the instructions that a macro
 * or the code generator asks for each has.
 *
 * Every name clang 23 knows is here, also of an extension vroom has nothing
 * for (sve, mops): the program may use it in assembly.  Which macros follow is
 * said in vroom/predefined-macros.cpp.
 *
 * The tables were taken once from clang 23: the predefined macros of each name
 * (-dM -E); an extension's `on` over armv8-a+nofp, its `off` under armv9.7-a
 * with all the others.  Complex, Jscvt and Frint come with an architecture
 * alone, and "no" does not take them back, as in clang.
 * `vtest a64features` holds them against macros that clang printed.
 */
#ifndef VCC_ARCH_A64_FEATURES_H
#define VCC_ARCH_A64_FEATURES_H

#include <array>
#include <cstdint>
#include <string_view>

namespace a64
{

/* a bit each */
inline constexpr uint32_t FeatureFp = 1u << 0;
inline constexpr uint32_t FeatureSimd = 1u << 1;
inline constexpr uint32_t FeatureAes = 1u << 2;
inline constexpr uint32_t FeatureSha2 = 1u << 3;
inline constexpr uint32_t FeatureSha3 = 1u << 4; /* with SHA-512 */
inline constexpr uint32_t FeatureSm4 = 1u << 5;  /* with SM3 */
inline constexpr uint32_t FeatureCrc32 = 1u << 6;
inline constexpr uint32_t FeatureAtomics = 1u << 7; /* lse */
inline constexpr uint32_t FeatureRdm = 1u << 8;     /* sqrdmlah */
inline constexpr uint32_t FeatureComplex = 1u << 9;
inline constexpr uint32_t FeatureJscvt = 1u << 10;
inline constexpr uint32_t FeatureRcpc = 1u << 11;
inline constexpr uint32_t FeatureDotprod = 1u << 12;
inline constexpr uint32_t FeatureFp16 = 1u << 13;
inline constexpr uint32_t FeatureFp16Fml = 1u << 14; /* fmlal */
inline constexpr uint32_t FeatureBf16 = 1u << 15;
inline constexpr uint32_t FeatureI8mm = 1u << 16;
inline constexpr uint32_t FeatureFrint = 1u << 17; /* frint32z and the like */
inline constexpr uint32_t FeatureBti = 1u << 18;
inline constexpr uint32_t FeaturePauth = 1u << 19;
inline constexpr uint32_t FeatureMemtag = 1u << 20;
inline constexpr uint32_t features_crypto =
    FeatureAes | FeatureSha2 | FeatureSha3 | FeatureSm4;

/* what every Mac with an arm64 processor has: the default there */
inline constexpr uint32_t features_apple_m1 =
    FeatureFp | FeatureSimd | FeatureAes | FeatureSha2 | FeatureSha3 |
    FeatureCrc32 | FeatureAtomics | FeatureRdm | FeatureComplex | FeatureJscvt |
    FeatureRcpc | FeatureDotprod | FeatureFp16 | FeatureFp16Fml | FeaturePauth;

struct Architecture {
    std::string_view name;
    uint8_t version = 0; /* 82: Armv8.2 */
    bool is_real_time = false;
    uint32_t features = 0;
};

struct Processor {
    std::string_view name;
    std::string_view architecture;
    uint32_t more = 0; /* than its architecture has */
};

struct Extension {
    std::string_view name;
    std::string_view other_name;
    std::string_view feature; /* -target-feature's name, if not `name` */
    uint32_t on = 0;          /* what +NAME turns on */
    uint32_t off = 0;         /* what +noNAME turns off */
};

inline constexpr auto architectures = std::to_array<Architecture>({
    {.name = "armv8-a", .version = 80, .features = FeatureFp | FeatureSimd},
    {.name = "armv8.1-a",
     .version = 81,
     .features =
         FeatureFp | FeatureSimd | FeatureCrc32 | FeatureAtomics | FeatureRdm},
    {.name = "armv8.2-a",
     .version = 82,
     .features =
         FeatureFp | FeatureSimd | FeatureCrc32 | FeatureAtomics | FeatureRdm},
    {.name = "armv8.3-a",
     .version = 83,
     .features = FeatureFp | FeatureSimd | FeatureCrc32 | FeatureAtomics |
                 FeatureRdm | FeatureComplex | FeatureJscvt | FeatureRcpc |
                 FeaturePauth},
    {.name = "armv8.4-a",
     .version = 84,
     .features = FeatureFp | FeatureSimd | FeatureCrc32 | FeatureAtomics |
                 FeatureRdm | FeatureComplex | FeatureJscvt | FeatureRcpc |
                 FeatureDotprod | FeaturePauth},
    {.name = "armv8.5-a",
     .version = 85,
     .features = FeatureFp | FeatureSimd | FeatureCrc32 | FeatureAtomics |
                 FeatureRdm | FeatureComplex | FeatureJscvt | FeatureRcpc |
                 FeatureDotprod | FeatureFrint | FeatureBti | FeaturePauth},
    {.name = "armv8.6-a",
     .version = 86,
     .features = FeatureFp | FeatureSimd | FeatureCrc32 | FeatureAtomics |
                 FeatureRdm | FeatureComplex | FeatureJscvt | FeatureRcpc |
                 FeatureDotprod | FeatureBf16 | FeatureI8mm | FeatureFrint |
                 FeatureBti | FeaturePauth},
    {.name = "armv8.7-a",
     .version = 87,
     .features = FeatureFp | FeatureSimd | FeatureCrc32 | FeatureAtomics |
                 FeatureRdm | FeatureComplex | FeatureJscvt | FeatureRcpc |
                 FeatureDotprod | FeatureBf16 | FeatureI8mm | FeatureFrint |
                 FeatureBti | FeaturePauth},
    {.name = "armv8.8-a",
     .version = 88,
     .features = FeatureFp | FeatureSimd | FeatureCrc32 | FeatureAtomics |
                 FeatureRdm | FeatureComplex | FeatureJscvt | FeatureRcpc |
                 FeatureDotprod | FeatureBf16 | FeatureI8mm | FeatureFrint |
                 FeatureBti | FeaturePauth},
    {.name = "armv8.9-a",
     .version = 89,
     .features = FeatureFp | FeatureSimd | FeatureCrc32 | FeatureAtomics |
                 FeatureRdm | FeatureComplex | FeatureJscvt | FeatureRcpc |
                 FeatureDotprod | FeatureBf16 | FeatureI8mm | FeatureFrint |
                 FeatureBti | FeaturePauth},
    {.name = "armv9-a",
     .version = 90,
     .features = FeatureFp | FeatureSimd | FeatureCrc32 | FeatureAtomics |
                 FeatureRdm | FeatureComplex | FeatureJscvt | FeatureRcpc |
                 FeatureDotprod | FeatureFp16 | FeatureFrint | FeatureBti |
                 FeaturePauth},
    {.name = "armv9.1-a",
     .version = 91,
     .features = FeatureFp | FeatureSimd | FeatureCrc32 | FeatureAtomics |
                 FeatureRdm | FeatureComplex | FeatureJscvt | FeatureRcpc |
                 FeatureDotprod | FeatureFp16 | FeatureBf16 | FeatureI8mm |
                 FeatureFrint | FeatureBti | FeaturePauth},
    {.name = "armv9.2-a",
     .version = 92,
     .features = FeatureFp | FeatureSimd | FeatureCrc32 | FeatureAtomics |
                 FeatureRdm | FeatureComplex | FeatureJscvt | FeatureRcpc |
                 FeatureDotprod | FeatureFp16 | FeatureBf16 | FeatureI8mm |
                 FeatureFrint | FeatureBti | FeaturePauth},
    {.name = "armv9.3-a",
     .version = 93,
     .features = FeatureFp | FeatureSimd | FeatureCrc32 | FeatureAtomics |
                 FeatureRdm | FeatureComplex | FeatureJscvt | FeatureRcpc |
                 FeatureDotprod | FeatureFp16 | FeatureBf16 | FeatureI8mm |
                 FeatureFrint | FeatureBti | FeaturePauth},
    {.name = "armv9.4-a",
     .version = 94,
     .features = FeatureFp | FeatureSimd | FeatureCrc32 | FeatureAtomics |
                 FeatureRdm | FeatureComplex | FeatureJscvt | FeatureRcpc |
                 FeatureDotprod | FeatureFp16 | FeatureBf16 | FeatureI8mm |
                 FeatureFrint | FeatureBti | FeaturePauth},
    {.name = "armv9.5-a",
     .version = 95,
     .features = FeatureFp | FeatureSimd | FeatureCrc32 | FeatureAtomics |
                 FeatureRdm | FeatureComplex | FeatureJscvt | FeatureRcpc |
                 FeatureDotprod | FeatureFp16 | FeatureBf16 | FeatureI8mm |
                 FeatureFrint | FeatureBti | FeaturePauth},
    {.name = "armv9.6-a",
     .version = 96,
     .features = FeatureFp | FeatureSimd | FeatureCrc32 | FeatureAtomics |
                 FeatureRdm | FeatureComplex | FeatureJscvt | FeatureRcpc |
                 FeatureDotprod | FeatureFp16 | FeatureBf16 | FeatureI8mm |
                 FeatureFrint | FeatureBti | FeaturePauth},
    {.name = "armv9.7-a",
     .version = 97,
     .features = FeatureFp | FeatureSimd | FeatureCrc32 | FeatureAtomics |
                 FeatureRdm | FeatureComplex | FeatureJscvt | FeatureRcpc |
                 FeatureDotprod | FeatureFp16 | FeatureBf16 | FeatureI8mm |
                 FeatureFrint | FeatureBti | FeaturePauth},
    {.name = "armv8-r",
     .version = 80,
     .is_real_time = true,
     .features = FeatureFp | FeatureSimd | FeatureCrc32 | FeatureAtomics |
                 FeatureRcpc | FeatureDotprod | FeatureFp16 | FeatureFp16Fml |
                 FeaturePauth},
});

inline constexpr auto processors = std::to_array<Processor>({
    {.name = "a64fx",
     .architecture = "armv8.2-a",
     .more = FeatureAes | FeatureSha2 | FeatureFp16},
    {.name = "ampere1",
     .architecture = "armv8.6-a",
     .more =
         FeatureAes | FeatureSha2 | FeatureSha3 | FeatureFp16 | FeatureFp16Fml},
    {.name = "ampere1a",
     .architecture = "armv8.6-a",
     .more = FeatureAes | FeatureSha2 | FeatureSha3 | FeatureSm4 | FeatureFp16 |
             FeatureFp16Fml | FeatureMemtag},
    {.name = "ampere1b",
     .architecture = "armv8.7-a",
     .more = FeatureAes | FeatureSha2 | FeatureSha3 | FeatureSm4 | FeatureFp16 |
             FeatureFp16Fml | FeatureMemtag},
    {.name = "ampere1c",
     .architecture = "armv9.2-a",
     .more = FeatureAes | FeatureSha2 | FeatureSha3 | FeatureSm4 |
             FeatureFp16Fml | FeatureMemtag},
    {.name = "apple-a10",
     .architecture = "armv8-a",
     .more = FeatureAes | FeatureSha2 | FeatureCrc32},
    {.name = "apple-a11",
     .architecture = "armv8.2-a",
     .more = FeatureAes | FeatureSha2 | FeatureFp16},
    {.name = "apple-a12",
     .architecture = "armv8.3-a",
     .more = FeatureAes | FeatureSha2 | FeatureFp16},
    {.name = "apple-a13",
     .architecture = "armv8.4-a",
     .more =
         FeatureAes | FeatureSha2 | FeatureSha3 | FeatureFp16 | FeatureFp16Fml},
    {.name = "apple-a14",
     .architecture = "armv8.4-a",
     .more =
         FeatureAes | FeatureSha2 | FeatureSha3 | FeatureFp16 | FeatureFp16Fml},
    {.name = "apple-a15",
     .architecture = "armv8.6-a",
     .more =
         FeatureAes | FeatureSha2 | FeatureSha3 | FeatureFp16 | FeatureFp16Fml},
    {.name = "apple-a16",
     .architecture = "armv8.6-a",
     .more =
         FeatureAes | FeatureSha2 | FeatureSha3 | FeatureFp16 | FeatureFp16Fml},
    {.name = "apple-a17",
     .architecture = "armv8.6-a",
     .more =
         FeatureAes | FeatureSha2 | FeatureSha3 | FeatureFp16 | FeatureFp16Fml},
    {.name = "apple-a18",
     .architecture = "armv8.7-a",
     .more =
         FeatureAes | FeatureSha2 | FeatureSha3 | FeatureFp16 | FeatureFp16Fml},
    {.name = "apple-a19",
     .architecture = "armv8.7-a",
     .more = FeatureAes | FeatureSha2 | FeatureSha3 | FeatureFp16 |
             FeatureFp16Fml | FeatureMemtag},
    {.name = "apple-a7",
     .architecture = "armv8-a",
     .more = FeatureAes | FeatureSha2},
    {.name = "apple-a8",
     .architecture = "armv8-a",
     .more = FeatureAes | FeatureSha2},
    {.name = "apple-a9",
     .architecture = "armv8-a",
     .more = FeatureAes | FeatureSha2},
    {.name = "apple-m1",
     .architecture = "armv8.4-a",
     .more =
         FeatureAes | FeatureSha2 | FeatureSha3 | FeatureFp16 | FeatureFp16Fml},
    {.name = "apple-m2",
     .architecture = "armv8.6-a",
     .more =
         FeatureAes | FeatureSha2 | FeatureSha3 | FeatureFp16 | FeatureFp16Fml},
    {.name = "apple-m3",
     .architecture = "armv8.6-a",
     .more =
         FeatureAes | FeatureSha2 | FeatureSha3 | FeatureFp16 | FeatureFp16Fml},
    {.name = "apple-m4",
     .architecture = "armv8.7-a",
     .more =
         FeatureAes | FeatureSha2 | FeatureSha3 | FeatureFp16 | FeatureFp16Fml},
    {.name = "apple-m5",
     .architecture = "armv8.7-a",
     .more = FeatureAes | FeatureSha2 | FeatureSha3 | FeatureFp16 |
             FeatureFp16Fml | FeatureMemtag},
    {.name = "apple-s10",
     .architecture = "armv8.6-a",
     .more =
         FeatureAes | FeatureSha2 | FeatureSha3 | FeatureFp16 | FeatureFp16Fml},
    {.name = "apple-s4",
     .architecture = "armv8.3-a",
     .more = FeatureAes | FeatureSha2 | FeatureFp16},
    {.name = "apple-s5",
     .architecture = "armv8.3-a",
     .more = FeatureAes | FeatureSha2 | FeatureFp16},
    {.name = "apple-s6",
     .architecture = "armv8.4-a",
     .more =
         FeatureAes | FeatureSha2 | FeatureSha3 | FeatureFp16 | FeatureFp16Fml},
    {.name = "apple-s7",
     .architecture = "armv8.4-a",
     .more =
         FeatureAes | FeatureSha2 | FeatureSha3 | FeatureFp16 | FeatureFp16Fml},
    {.name = "apple-s8",
     .architecture = "armv8.4-a",
     .more =
         FeatureAes | FeatureSha2 | FeatureSha3 | FeatureFp16 | FeatureFp16Fml},
    {.name = "apple-s9",
     .architecture = "armv8.6-a",
     .more =
         FeatureAes | FeatureSha2 | FeatureSha3 | FeatureFp16 | FeatureFp16Fml},
    {.name = "armagicpu",
     .architecture = "armv9.2-a",
     .more = FeatureFp16Fml | FeatureMemtag},
    {.name = "c1-nano",
     .architecture = "armv9.3-a",
     .more = FeatureFp16Fml | FeatureMemtag},
    {.name = "c1-premium",
     .architecture = "armv9.3-a",
     .more = FeatureFp16Fml | FeatureMemtag},
    {.name = "c1-pro",
     .architecture = "armv9.3-a",
     .more = FeatureFp16Fml | FeatureMemtag},
    {.name = "c1-ultra",
     .architecture = "armv9.3-a",
     .more = FeatureFp16Fml | FeatureMemtag},
    {.name = "carmel",
     .architecture = "armv8.2-a",
     .more = FeatureAes | FeatureSha2 | FeatureFp16},
    {.name = "cobalt-100",
     .architecture = "armv9-a",
     .more = FeatureFp16Fml | FeatureBf16 | FeatureI8mm | FeatureMemtag},
    {.name = "cortex-a320",
     .architecture = "armv9.2-a",
     .more = FeatureFp16Fml | FeatureMemtag},
    {.name = "cortex-a34",
     .architecture = "armv8-a",
     .more = FeatureAes | FeatureSha2 | FeatureCrc32},
    {.name = "cortex-a35",
     .architecture = "armv8-a",
     .more = FeatureAes | FeatureSha2 | FeatureCrc32},
    {.name = "cortex-a510",
     .architecture = "armv9-a",
     .more = FeatureFp16Fml | FeatureBf16 | FeatureI8mm | FeatureMemtag},
    {.name = "cortex-a520",
     .architecture = "armv9.2-a",
     .more = FeatureFp16Fml | FeatureMemtag},
    {.name = "cortex-a520ae",
     .architecture = "armv9.2-a",
     .more = FeatureFp16Fml | FeatureMemtag},
    {.name = "cortex-a53",
     .architecture = "armv8-a",
     .more = FeatureAes | FeatureSha2 | FeatureCrc32},
    {.name = "cortex-a55",
     .architecture = "armv8.2-a",
     .more =
         FeatureAes | FeatureSha2 | FeatureRcpc | FeatureDotprod | FeatureFp16},
    {.name = "cortex-a57",
     .architecture = "armv8-a",
     .more = FeatureAes | FeatureSha2 | FeatureCrc32},
    {.name = "cortex-a65",
     .architecture = "armv8.2-a",
     .more =
         FeatureAes | FeatureSha2 | FeatureRcpc | FeatureDotprod | FeatureFp16},
    {.name = "cortex-a65ae",
     .architecture = "armv8.2-a",
     .more =
         FeatureAes | FeatureSha2 | FeatureRcpc | FeatureDotprod | FeatureFp16},
    {.name = "cortex-a710",
     .architecture = "armv9-a",
     .more = FeatureFp16Fml | FeatureBf16 | FeatureI8mm | FeatureMemtag},
    {.name = "cortex-a715",
     .architecture = "armv9-a",
     .more = FeatureFp16Fml | FeatureBf16 | FeatureI8mm | FeatureMemtag},
    {.name = "cortex-a72",
     .architecture = "armv8-a",
     .more = FeatureAes | FeatureSha2 | FeatureCrc32},
    {.name = "cortex-a720",
     .architecture = "armv9.2-a",
     .more = FeatureFp16Fml | FeatureMemtag},
    {.name = "cortex-a720ae",
     .architecture = "armv9.2-a",
     .more = FeatureFp16Fml | FeatureMemtag},
    {.name = "cortex-a725",
     .architecture = "armv9.2-a",
     .more = FeatureFp16Fml | FeatureMemtag},
    {.name = "cortex-a73",
     .architecture = "armv8-a",
     .more = FeatureAes | FeatureSha2 | FeatureCrc32},
    {.name = "cortex-a75",
     .architecture = "armv8.2-a",
     .more =
         FeatureAes | FeatureSha2 | FeatureRcpc | FeatureDotprod | FeatureFp16},
    {.name = "cortex-a76",
     .architecture = "armv8.2-a",
     .more =
         FeatureAes | FeatureSha2 | FeatureRcpc | FeatureDotprod | FeatureFp16},
    {.name = "cortex-a76ae",
     .architecture = "armv8.2-a",
     .more =
         FeatureAes | FeatureSha2 | FeatureRcpc | FeatureDotprod | FeatureFp16},
    {.name = "cortex-a77",
     .architecture = "armv8.2-a",
     .more =
         FeatureAes | FeatureSha2 | FeatureRcpc | FeatureDotprod | FeatureFp16},
    {.name = "cortex-a78",
     .architecture = "armv8.2-a",
     .more =
         FeatureAes | FeatureSha2 | FeatureRcpc | FeatureDotprod | FeatureFp16},
    {.name = "cortex-a78ae",
     .architecture = "armv8.2-a",
     .more =
         FeatureAes | FeatureSha2 | FeatureRcpc | FeatureDotprod | FeatureFp16},
    {.name = "cortex-a78c",
     .architecture = "armv8.2-a",
     .more = FeatureAes | FeatureSha2 | FeatureRcpc | FeatureDotprod |
             FeatureFp16 | FeaturePauth},
    {.name = "cortex-r82", .architecture = "armv8-r", .more = 0},
    {.name = "cortex-r82ae", .architecture = "armv8-r", .more = 0},
    {.name = "cortex-x1",
     .architecture = "armv8.2-a",
     .more =
         FeatureAes | FeatureSha2 | FeatureRcpc | FeatureDotprod | FeatureFp16},
    {.name = "cortex-x1c",
     .architecture = "armv8.2-a",
     .more = FeatureAes | FeatureSha2 | FeatureRcpc | FeatureDotprod |
             FeatureFp16 | FeaturePauth},
    {.name = "cortex-x2",
     .architecture = "armv9-a",
     .more = FeatureFp16Fml | FeatureBf16 | FeatureI8mm | FeatureMemtag},
    {.name = "cortex-x3",
     .architecture = "armv9-a",
     .more = FeatureFp16Fml | FeatureBf16 | FeatureI8mm | FeatureMemtag},
    {.name = "cortex-x4",
     .architecture = "armv9.2-a",
     .more = FeatureFp16Fml | FeatureMemtag},
    {.name = "cortex-x925",
     .architecture = "armv9.2-a",
     .more = FeatureFp16Fml | FeatureMemtag},
    {.name = "cyclone",
     .architecture = "armv8-a",
     .more = FeatureAes | FeatureSha2},
    {.name = "exynos-m3",
     .architecture = "armv8-a",
     .more = FeatureAes | FeatureSha2 | FeatureCrc32},
    {.name = "exynos-m4",
     .architecture = "armv8.2-a",
     .more = FeatureAes | FeatureSha2 | FeatureDotprod | FeatureFp16},
    {.name = "exynos-m5",
     .architecture = "armv8.2-a",
     .more = FeatureAes | FeatureSha2 | FeatureDotprod | FeatureFp16},
    {.name = "falkor",
     .architecture = "armv8-a",
     .more = FeatureAes | FeatureSha2 | FeatureCrc32},
    {.name = "fujitsu-monaka",
     .architecture = "armv9.3-a",
     .more =
         FeatureAes | FeatureSha2 | FeatureSha3 | FeatureSm4 | FeatureFp16Fml},
    {.name = "gb10",
     .architecture = "armv9.2-a",
     .more = FeatureAes | FeatureSha2 | FeatureSha3 | FeatureSm4 |
             FeatureFp16Fml | FeatureMemtag},
    {.name = "generic", .architecture = "armv8-a", .more = 0},
    {.name = "grace",
     .architecture = "armv9-a",
     .more = FeatureAes | FeatureSha2 | FeatureSha3 | FeatureSm4 |
             FeatureFp16Fml | FeatureBf16 | FeatureI8mm | FeatureMemtag},
    {.name = "hip12",
     .architecture = "armv8.7-a",
     .more = FeatureAes | FeatureSha2 | FeatureSha3 | FeatureSm4 | FeatureFp16 |
             FeatureFp16Fml},
    {.name = "kryo",
     .architecture = "armv8-a",
     .more = FeatureAes | FeatureSha2 | FeatureCrc32},
    {.name = "neoverse-512tvb",
     .architecture = "armv8.4-a",
     .more = FeatureAes | FeatureSha2 | FeatureSha3 | FeatureSm4 | FeatureFp16 |
             FeatureFp16Fml | FeatureBf16 | FeatureI8mm},
    {.name = "neoverse-e1",
     .architecture = "armv8.2-a",
     .more =
         FeatureAes | FeatureSha2 | FeatureRcpc | FeatureDotprod | FeatureFp16},
    {.name = "neoverse-n1",
     .architecture = "armv8.2-a",
     .more =
         FeatureAes | FeatureSha2 | FeatureRcpc | FeatureDotprod | FeatureFp16},
    {.name = "neoverse-n2",
     .architecture = "armv9-a",
     .more = FeatureFp16Fml | FeatureBf16 | FeatureI8mm | FeatureMemtag},
    {.name = "neoverse-n3",
     .architecture = "armv9.2-a",
     .more = FeatureFp16Fml | FeatureMemtag},
    {.name = "neoverse-v1",
     .architecture = "armv8.4-a",
     .more = FeatureAes | FeatureSha2 | FeatureSha3 | FeatureSm4 | FeatureFp16 |
             FeatureFp16Fml | FeatureBf16 | FeatureI8mm},
    {.name = "neoverse-v2",
     .architecture = "armv9-a",
     .more = FeatureFp16Fml | FeatureBf16 | FeatureI8mm | FeatureMemtag},
    {.name = "neoverse-v3",
     .architecture = "armv9.2-a",
     .more = FeatureFp16Fml | FeatureMemtag},
    {.name = "neoverse-v3ae",
     .architecture = "armv9.2-a",
     .more = FeatureFp16Fml | FeatureMemtag},
    {.name = "olympus",
     .architecture = "armv9.2-a",
     .more = FeatureAes | FeatureSha2 | FeatureSha3 | FeatureSm4 |
             FeatureFp16Fml | FeatureMemtag},
    {.name = "oryon-1",
     .architecture = "armv8.6-a",
     .more = FeatureAes | FeatureSha2 | FeatureSha3 | FeatureSm4},
    {.name = "rigel",
     .architecture = "armv9.2-a",
     .more = FeatureAes | FeatureSha2 | FeatureSha3 | FeatureSm4 |
             FeatureFp16Fml | FeatureMemtag},
    {.name = "saphira",
     .architecture = "armv8.4-a",
     .more = FeatureAes | FeatureSha2},
    {.name = "thunderx",
     .architecture = "armv8-a",
     .more = FeatureAes | FeatureSha2 | FeatureCrc32},
    {.name = "thunderx2t99",
     .architecture = "armv8.1-a",
     .more = FeatureAes | FeatureSha2},
    {.name = "thunderx3t110",
     .architecture = "armv8.3-a",
     .more = FeatureAes | FeatureSha2},
    {.name = "thunderxt81",
     .architecture = "armv8-a",
     .more = FeatureAes | FeatureSha2 | FeatureCrc32},
    {.name = "thunderxt83",
     .architecture = "armv8-a",
     .more = FeatureAes | FeatureSha2 | FeatureCrc32},
    {.name = "thunderxt88",
     .architecture = "armv8-a",
     .more = FeatureAes | FeatureSha2 | FeatureCrc32},
    {.name = "tsv110",
     .architecture = "armv8.2-a",
     .more = FeatureAes | FeatureSha2 | FeatureDotprod | FeatureFp16 |
             FeatureFp16Fml},
});

inline constexpr auto extensions = std::to_array<Extension>({
    {.name = "aes",
     .on = FeatureFp | FeatureSimd | FeatureAes,
     .off = FeatureAes},
    {.name = "bf16",
     .on = FeatureFp | FeatureSimd | FeatureBf16,
     .off = FeatureBf16},
    {.name = "brbe", .on = 0, .off = 0},
    {.name = "bti", .on = FeatureBti, .off = FeatureBti},
    {.name = "btie", .on = 0, .off = 0},
    {.name = "cmpbr", .on = 0, .off = 0},
    {.name = "fcma",
     .feature = "complxnum",
     .on = FeatureFp | FeatureSimd,
     .off = 0},
    {.name = "cpa", .on = 0, .off = 0},
    {.name = "crc", .on = FeatureCrc32, .off = FeatureCrc32},
    {.name = "crypto",
     .on = FeatureFp | FeatureSimd | FeatureAes | FeatureSha2,
     .off = FeatureAes | FeatureSha2 | FeatureSha3 | FeatureSm4},
    {.name = "cssc", .on = 0, .off = 0},
    {.name = "d128", .on = FeatureAtomics, .off = 0},
    {.name = "dit", .on = 0, .off = 0},
    {.name = "dotprod",
     .on = FeatureFp | FeatureSimd | FeatureDotprod,
     .off = FeatureDotprod},
    {.name = "f16f32dot",
     .on = FeatureFp | FeatureSimd | FeatureFp16,
     .off = 0},
    {.name = "f16f32mm", .on = FeatureFp | FeatureSimd | FeatureFp16, .off = 0},
    {.name = "f16mm", .on = FeatureFp | FeatureSimd | FeatureFp16, .off = 0},
    {.name = "f32mm", .on = FeatureFp | FeatureFp16, .off = 0},
    {.name = "f64mm", .on = FeatureFp | FeatureFp16, .off = 0},
    {.name = "f8f16mm", .on = FeatureFp | FeatureSimd, .off = 0},
    {.name = "f8f32mm", .on = FeatureFp | FeatureSimd, .off = 0},
    {.name = "faminmax", .on = FeatureFp | FeatureSimd, .off = 0},
    {.name = "flagm", .on = 0, .off = 0},
    {.name = "fp",
     .feature = "fp-armv8",
     .on = FeatureFp,
     .off = FeatureFp | FeatureSimd | FeatureAes | FeatureSha2 | FeatureSha3 |
            FeatureSm4 | FeatureDotprod | FeatureFp16 | FeatureFp16Fml |
            FeatureBf16 | FeatureI8mm},
    {.name = "fp16fml",
     .on = FeatureFp | FeatureSimd | FeatureFp16 | FeatureFp16Fml,
     .off = FeatureFp16Fml},
    {.name = "fp8", .on = FeatureFp | FeatureSimd, .off = 0},
    {.name = "fp8dot2", .on = FeatureFp | FeatureSimd, .off = 0},
    {.name = "fp8dot4", .on = FeatureFp | FeatureSimd, .off = 0},
    {.name = "fp8fma", .on = FeatureFp | FeatureSimd, .off = 0},
    {.name = "fprcvt", .on = FeatureFp, .off = 0},
    {.name = "fp16",
     .feature = "fullfp16",
     .on = FeatureFp | FeatureFp16,
     .off = FeatureFp16 | FeatureFp16Fml},
    {.name = "gcie", .on = 0, .off = 0},
    {.name = "gcs", .on = 0, .off = 0},
    {.name = "hbc", .on = 0, .off = 0},
    {.name = "hinte", .on = 0, .off = 0},
    {.name = "i8mm",
     .on = FeatureFp | FeatureSimd | FeatureI8mm,
     .off = FeatureI8mm},
    {.name = "ite", .on = 0, .off = 0},
    {.name = "jscvt", .feature = "jsconv", .on = FeatureFp, .off = 0},
    {.name = "ls64", .on = 0, .off = 0},
    {.name = "lscp", .on = 0, .off = 0},
    {.name = "lse", .on = FeatureAtomics, .off = FeatureAtomics},
    {.name = "lse128", .on = FeatureAtomics, .off = 0},
    {.name = "lsfe", .on = FeatureFp, .off = 0},
    {.name = "lsui", .on = 0, .off = 0},
    {.name = "lut", .on = FeatureFp | FeatureSimd, .off = 0},
    {.name = "mops", .on = 0, .off = 0},
    {.name = "mops-go", .on = FeatureMemtag, .off = 0},
    {.name = "memtag",
     .feature = "mte",
     .on = FeatureMemtag,
     .off = FeatureMemtag},
    {.name = "mtetc", .on = FeatureMemtag, .off = 0},
    {.name = "simd",
     .feature = "neon",
     .on = FeatureFp | FeatureSimd,
     .off = FeatureSimd | FeatureAes | FeatureSha2 | FeatureSha3 | FeatureSm4 |
            FeatureDotprod | FeatureFp16Fml | FeatureBf16 | FeatureI8mm},
    {.name = "occmo", .on = 0, .off = 0},
    {.name = "pauth", .on = FeaturePauth, .off = FeaturePauth},
    {.name = "pauth-lr", .on = FeaturePauth, .off = 0},
    {.name = "pmuv3", .feature = "perfmon", .on = 0, .off = 0},
    {.name = "poe2", .on = 0, .off = 0},
    {.name = "pops", .on = 0, .off = 0},
    {.name = "predres", .on = 0, .off = 0},
    {.name = "rng", .feature = "rand", .on = 0, .off = 0},
    {.name = "ras", .on = 0, .off = 0},
    {.name = "rasv2", .on = 0, .off = 0},
    {.name = "rcpc", .on = FeatureRcpc, .off = FeatureRcpc},
    {.name = "rcpc3", .on = FeatureRcpc, .off = 0},
    {.name = "rdm",
     .other_name = "rdma",
     .on = FeatureFp | FeatureSimd,
     .off = 0},
    {.name = "sb", .on = 0, .off = 0},
    {.name = "sha2",
     .on = FeatureFp | FeatureSimd | FeatureSha2,
     .off = FeatureSha2 | FeatureSha3},
    {.name = "sha3",
     .on = FeatureFp | FeatureSimd | FeatureSha2 | FeatureSha3,
     .off = FeatureSha3},
    {.name = "sm4",
     .on = FeatureFp | FeatureSimd | FeatureSm4,
     .off = FeatureSm4},
    {.name = "sme",
     .on = FeatureFp | FeatureSimd | FeatureFp16 | FeatureBf16,
     .off = 0},
    {.name = "sme-b16b16",
     .on = FeatureFp | FeatureSimd | FeatureFp16 | FeatureBf16,
     .off = 0},
    {.name = "sme-f16f16",
     .on = FeatureFp | FeatureSimd | FeatureFp16 | FeatureBf16,
     .off = 0},
    {.name = "sme-f64f64",
     .on = FeatureFp | FeatureSimd | FeatureFp16 | FeatureBf16,
     .off = 0},
    {.name = "sme-f8f16",
     .on = FeatureFp | FeatureSimd | FeatureFp16 | FeatureBf16,
     .off = 0},
    {.name = "sme-f8f32",
     .on = FeatureFp | FeatureSimd | FeatureFp16 | FeatureBf16,
     .off = 0},
    {.name = "sme-fa64",
     .on = FeatureFp | FeatureSimd | FeatureFp16 | FeatureBf16,
     .off = 0},
    {.name = "sme-i16i64",
     .on = FeatureFp | FeatureSimd | FeatureFp16 | FeatureBf16,
     .off = 0},
    {.name = "sme-lutv2",
     .on = FeatureFp | FeatureSimd | FeatureFp16 | FeatureBf16,
     .off = 0},
    {.name = "sme-mop4",
     .on = FeatureFp | FeatureSimd | FeatureFp16 | FeatureBf16,
     .off = 0},
    {.name = "sme-tmop",
     .on = FeatureFp | FeatureSimd | FeatureFp16 | FeatureBf16,
     .off = 0},
    {.name = "sme2",
     .on = FeatureFp | FeatureSimd | FeatureFp16 | FeatureBf16,
     .off = 0},
    {.name = "sme2p1",
     .on = FeatureFp | FeatureSimd | FeatureFp16 | FeatureBf16,
     .off = 0},
    {.name = "sme2p2",
     .on = FeatureFp | FeatureSimd | FeatureFp16 | FeatureBf16,
     .off = 0},
    {.name = "sme2p3",
     .on = FeatureFp | FeatureSimd | FeatureFp16 | FeatureBf16,
     .off = 0},
    {.name = "profile", .feature = "spe", .on = 0, .off = 0},
    {.name = "predres2", .feature = "specres2", .on = 0, .off = 0},
    {.name = "ssbs", .on = 0, .off = 0},
    {.name = "ssve-aes",
     .on = FeatureFp | FeatureSimd | FeatureAes | FeatureFp16 | FeatureBf16,
     .off = 0},
    {.name = "ssve-bitperm",
     .on = FeatureFp | FeatureSimd | FeatureFp16 | FeatureBf16,
     .off = 0},
    {.name = "ssve-fexpa",
     .on = FeatureFp | FeatureSimd | FeatureFp16 | FeatureBf16,
     .off = 0},
    {.name = "ssve-fp8dot2",
     .on = FeatureFp | FeatureSimd | FeatureFp16 | FeatureBf16,
     .off = 0},
    {.name = "ssve-fp8dot4",
     .on = FeatureFp | FeatureSimd | FeatureFp16 | FeatureBf16,
     .off = 0},
    {.name = "ssve-fp8fma",
     .on = FeatureFp | FeatureSimd | FeatureFp16 | FeatureBf16,
     .off = 0},
    {.name = "sve", .on = FeatureFp | FeatureFp16, .off = 0},
    {.name = "sve-aes",
     .on = FeatureFp | FeatureSimd | FeatureAes | FeatureFp16,
     .off = 0},
    {.name = "sve-aes2", .on = 0, .off = 0},
    {.name = "sve-b16b16", .on = 0, .off = 0},
    {.name = "sve-b16mm", .on = FeatureFp | FeatureFp16, .off = 0},
    {.name = "sve-bfscale", .on = 0, .off = 0},
    {.name = "sve-bitperm", .on = FeatureFp16, .off = 0},
    {.name = "sve-f16f32mm", .on = FeatureFp | FeatureFp16, .off = 0},
    {.name = "sve-sha3",
     .on = FeatureFp | FeatureSimd | FeatureSha2 | FeatureSha3,
     .off = 0},
    {.name = "sve-sm4", .on = FeatureFp | FeatureSimd | FeatureSm4, .off = 0},
    {.name = "sve2", .on = FeatureFp | FeatureFp16, .off = 0},
    {.name = "sve2-aes",
     .on = FeatureFp | FeatureSimd | FeatureAes | FeatureFp16,
     .off = 0},
    {.name = "sve2-bitperm", .on = FeatureFp | FeatureFp16, .off = 0},
    {.name = "sve2-sha3",
     .on = FeatureFp | FeatureSimd | FeatureSha2 | FeatureSha3 | FeatureFp16,
     .off = 0},
    {.name = "sve2-sm4",
     .on = FeatureFp | FeatureSimd | FeatureSm4 | FeatureFp16,
     .off = 0},
    {.name = "sve2p1", .on = FeatureFp | FeatureFp16, .off = 0},
    {.name = "sve2p2", .on = FeatureFp | FeatureFp16, .off = 0},
    {.name = "sve2p3", .on = FeatureFp | FeatureFp16, .off = 0},
    {.name = "tev", .on = 0, .off = 0},
    {.name = "the", .on = 0, .off = 0},
    {.name = "tlbid", .on = 0, .off = 0},
    {.name = "tlbiw", .on = 0, .off = 0},
    {.name = "wfxt", .on = 0, .off = 0},
});

} // namespace a64

#endif
