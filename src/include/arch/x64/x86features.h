/* The x86-64 target's feature sets: lookup by name, a CPU's features, and what -mF, -mno-F and
   the target attribute change.  The facts are LLVM 23's X86TargetParser's, in the generated
   x86features-data.h; no runtime LLVM dependency. */
#ifndef VCC_X86FEATURES_H
#define VCC_X86FEATURES_H
#include "arch/x64/x86features-data.h"
#include <array>
#include <stdint.h>
#include <string.h>
/* arch/'s users are not in its namespace yet and keep the prefixed name */
using X86Features = x64::FeatureSet;
static inline bool x86_feature_has(X86Features f, unsigned bit)
{
    return (f.bits[bit / 64] >> (bit % 64)) & 1;
}
static inline int x86_feature_find(const char *name)
{
    for (unsigned i = 0; i < X86_FEATURE_COUNT; i++)
        if (!strcmp(name, x86_feature_names[i]))
            return static_cast<int>(i);
    return -1;
}
static inline bool x86_cpu_features(const char *name, X86Features *out)
{
    for (const auto &x86_cpu : x86_cpus)
        if (!strcmp(name, x86_cpu.name)) {
            *out = x86_cpu.features;
            for (unsigned bit = 0; bit < X86_FEATURE_COUNT; bit++)
                if (x86_feature_has(*out, bit))
                    for (unsigned j = 0; j < X86_FEATURE_WORDS; j++)
                        out->bits[j] |=
                            x86_feature_deps[bit].enabled_with.bits[j];
            return true;
        }
    return false;
}
static inline bool x86_features_subset(X86Features need, X86Features have)
{
    for (unsigned i = 0; i < X86_FEATURE_WORDS; i++)
        if (need.bits[i] & ~have.bits[i])
            return false;
    return true;
}
namespace x64
{
/* what enabling (-mF) or disabling (-mno-F) feature `bit` changes besides itself */
constexpr const FeatureSet &feature_dependency(unsigned bit, bool enable)
{
    if (enable)
        return x86_feature_deps[bit].enabled_with;
    return x86_feature_deps[bit].disabled_with;
}
/* feature `bit` alone put into `set` or taken out of it */
constexpr void feature_mark(FeatureSet *set, unsigned bit, bool present)
{
    if (present)
        set->bits[bit / 64] |= UINT64_C(1) << (bit % 64);
    else
        set->bits[bit / 64] &= ~(UINT64_C(1) << (bit % 64));
}
} // namespace x64
/* Frontend aliases expand as ordered primitive feature changes. */
static inline X86Features x86_feature_change(unsigned bit, bool enable)
{
    X86Features change = x64::feature_dependency(bit, enable);
    if (bit == X86_FEATURE_APXF) {
        static constexpr auto parts = std::to_array<unsigned>(
            {X86_FEATURE_EGPR, X86_FEATURE_PUSH2POP2, X86_FEATURE_PPX,
             X86_FEATURE_NDD, X86_FEATURE_CCMP, X86_FEATURE_NF, X86_FEATURE_ZU,
             X86_FEATURE_JMPABS});
        for (unsigned part : parts) {
            const X86Features &more = x64::feature_dependency(part, enable);
            for (unsigned i = 0; i < X86_FEATURE_WORDS; i++)
                change.bits[i] |= more.bits[i];
        }
    }
    return change;
}
static inline void x86_feature_apply(X86Features *f, unsigned bit, bool enable)
{
    X86Features change = x86_feature_change(bit, enable);
    for (unsigned i = 0; i < X86_FEATURE_WORDS; i++) {
        if (enable)
            f->bits[i] |= change.bits[i];
        else
            f->bits[i] &= ~change.bits[i];
    }
}
/* Frontend-only weak implications, applied after explicit options and strong dependencies. */
static inline void x86_features_finish(X86Features *f, X86Features disabled)
{
    struct Weak {
        unsigned feature;
        unsigned implies;
    };
    static constexpr auto weak = std::to_array<Weak>(
        {{.feature = X86_FEATURE_SSE42, .implies = X86_FEATURE_POPCNT},
         {.feature = X86_FEATURE_SSE42, .implies = X86_FEATURE_CRC32},
         {.feature = X86_FEATURE_SSE, .implies = X86_FEATURE_MMX},
         {.feature = X86_FEATURE_AVX, .implies = X86_FEATURE_XSAVE}});
    for (const Weak &w : weak)
        if (x86_feature_has(*f, w.feature) &&
            !x86_feature_has(disabled, w.implies))
            f->bits[w.implies / 64] |= UINT64_C(1) << (w.implies % 64);
}
#endif
