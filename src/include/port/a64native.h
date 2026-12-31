/*
 * -mcpu=native on an arm64 host: what the system says the processor has, as
 * a64::Feature bits.  Linux gives two words of bits (its uapi asm/hwcap.h),
 * whose mapping is apart so that a test can feed them; macOS a name each.
 */
#ifndef VCC_PORT_A64NATIVE_H
#define VCC_PORT_A64NATIVE_H
#include <array>
#include <stdint.h>
#include "arch/a64/features.h"
#if defined(__aarch64__) && defined(__linux__)
#include <sys/auxv.h>
#elif defined(__aarch64__) && defined(__APPLE__)
#include <sys/sysctl.h>
#endif

namespace port
{

/* AT_HWCAP and AT_HWCAP2 */
inline uint32_t a64_features_of_linux(uint64_t first, uint64_t second)
{
    struct Row {
        uint32_t feature;
        uint64_t first, second;
    };
    constexpr auto bit = [](unsigned n) { return uint64_t{1} << n; };
    static constexpr auto rows = std::to_array<Row>({
        {.feature = a64::FeatureFp, .first = bit(0), .second = 0},
        {.feature = a64::FeatureSimd, .first = bit(1), .second = 0},
        {.feature = a64::FeatureAes, .first = bit(3) | bit(4), .second = 0},
        {.feature = a64::FeatureSha2, .first = bit(5) | bit(6), .second = 0},
        {.feature = a64::FeatureCrc32, .first = bit(7), .second = 0},
        {.feature = a64::FeatureAtomics, .first = bit(8), .second = 0},
        {.feature = a64::FeatureFp16, .first = bit(9) | bit(10), .second = 0},
        {.feature = a64::FeatureRdm, .first = bit(12), .second = 0},
        {.feature = a64::FeatureJscvt, .first = bit(13), .second = 0},
        {.feature = a64::FeatureComplex, .first = bit(14), .second = 0},
        {.feature = a64::FeatureRcpc, .first = bit(15), .second = 0},
        {.feature = a64::FeatureSha3, .first = bit(17) | bit(21), .second = 0},
        {.feature = a64::FeatureSm4, .first = bit(18) | bit(19), .second = 0},
        {.feature = a64::FeatureDotprod, .first = bit(20), .second = 0},
        {.feature = a64::FeatureFp16Fml, .first = bit(23), .second = 0},
        {.feature = a64::FeaturePauth, .first = bit(30) | bit(31), .second = 0},
        {.feature = a64::FeatureFrint, .first = 0, .second = bit(8)},
        {.feature = a64::FeatureI8mm, .first = 0, .second = bit(13)},
        {.feature = a64::FeatureBf16, .first = 0, .second = bit(14)},
        {.feature = a64::FeatureBti, .first = 0, .second = bit(17)},
    });
    uint32_t features = 0;
    for (const Row &row : rows)
        if ((first & row.first) == row.first &&
            (second & row.second) == row.second)
            features |= row.feature;
    return features;
}

/* 0: not an arm64 host, or it cannot be asked */
inline uint32_t a64_native_features()
{
#if defined(__aarch64__) && defined(__linux__)
    return a64_features_of_linux(getauxval(AT_HWCAP), getauxval(AT_HWCAP2));
#elif defined(__aarch64__) && defined(__APPLE__)
    struct Row {
        uint32_t feature;
        const char *name;
    };
    static constexpr auto rows = std::to_array<Row>({
        {.feature = a64::FeatureAes, .name = "FEAT_AES"},
        {.feature = a64::FeatureSha2, .name = "FEAT_SHA256"},
        {.feature = a64::FeatureCrc32, .name = "FEAT_CRC32"},
        {.feature = a64::FeatureAtomics, .name = "FEAT_LSE"},
        {.feature = a64::FeatureFp16, .name = "FEAT_FP16"},
        {.feature = a64::FeatureRdm, .name = "FEAT_RDM"},
        {.feature = a64::FeatureJscvt, .name = "FEAT_JSCVT"},
        {.feature = a64::FeatureComplex, .name = "FEAT_FCMA"},
        {.feature = a64::FeatureRcpc, .name = "FEAT_LRCPC"},
        {.feature = a64::FeatureSha3, .name = "FEAT_SHA3"},
        {.feature = a64::FeatureDotprod, .name = "FEAT_DotProd"},
        {.feature = a64::FeatureFp16Fml, .name = "FEAT_FHM"},
        {.feature = a64::FeaturePauth, .name = "FEAT_PAuth"},
        {.feature = a64::FeatureFrint, .name = "FEAT_FRINTTS"},
        {.feature = a64::FeatureI8mm, .name = "FEAT_I8MM"},
        {.feature = a64::FeatureBf16, .name = "FEAT_BF16"},
        {.feature = a64::FeatureBti, .name = "FEAT_BTI"},
    });
    uint32_t features = a64::FeatureFp | a64::FeatureSimd;
    for (const Row &row : rows) {
        std::array<char, 48> name = {"hw.optional.arm."};
        size_t end = 16;
        for (const char *c = row.name; *c; c++)
            name[end++] = *c;
        int value = 0;
        size_t size = sizeof value;
        if (!sysctlbyname(name.data(), &value, &size, nullptr, 0) && value)
            features |= row.feature;
    }
    return features;
#else
    return 0;
#endif
}

} // namespace port
#endif
