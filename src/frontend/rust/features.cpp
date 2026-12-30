/* features.cpp: the names of instruction sets (features.h) */
module;

#include <array>
#include <stddef.h>
#include <string_view>

module rust;

import :internal;

extern "C++" {

namespace rust
{

struct FeatureRow {
    std::string_view name;
    /* C's name of it, where that is another */
    std::string_view in_c;
    /* the rows above that this one is on top of */
    std::string_view on, and_on, and_on_too;
};

/* reference.attributes.codegen.target_feature.x86 */
static constexpr auto x86_features = std::to_array<FeatureRow>({
    {.name = "fxsr"},
    {.name = "sse"},
    {.name = "sse2", .on = "sse"},
    {.name = "sse3", .on = "sse2"},
    {.name = "ssse3", .on = "sse3"},
    {.name = "sse4.1", .on = "ssse3"},
    {.name = "sse4.2", .on = "sse4.1"},
    {.name = "sse4a", .on = "sse3"},
    {.name = "avx", .on = "sse4.2"},
    {.name = "avx2", .on = "avx"},
    {.name = "f16c", .on = "avx"},
    {.name = "fma", .on = "avx"},
    {.name = "avx512f", .on = "avx2", .and_on = "fma", .and_on_too = "f16c"},
    {.name = "avx512bw", .on = "avx512f"},
    {.name = "avx512cd", .on = "avx512f"},
    {.name = "avx512dq", .on = "avx512f"},
    {.name = "avx512vl", .on = "avx512f"},
    {.name = "avx512ifma", .on = "avx512f"},
    {.name = "avx512vbmi", .on = "avx512bw"},
    {.name = "avx512vbmi2", .on = "avx512bw"},
    {.name = "avx512vnni", .on = "avx512f"},
    {.name = "avx512bitalg", .on = "avx512bw"},
    {.name = "avx512vpopcntdq", .on = "avx512f"},
    {.name = "aes", .on = "sse2"},
    {.name = "pclmulqdq", .in_c = "pclmul", .on = "sse2"},
    {.name = "sha", .on = "sse2"},
    {.name = "gfni", .on = "sse2"},
    {.name = "vaes", .on = "avx2", .and_on = "aes"},
    {.name = "vpclmulqdq", .on = "avx", .and_on = "pclmulqdq"},
    {.name = "adx"},
    {.name = "bmi1", .in_c = "bmi"},
    {.name = "bmi2"},
    {.name = "cmpxchg16b", .in_c = "cx16"},
    {.name = "lzcnt"},
    {.name = "movbe"},
    {.name = "popcnt"},
    {.name = "rdrand", .in_c = "rdrnd"},
    {.name = "rdseed"},
    {.name = "tbm"},
    {.name = "xsave"},
    {.name = "xsavec", .on = "xsave"},
    {.name = "xsaveopt", .on = "xsave"},
    {.name = "xsaves", .on = "xsave"},
    {.name = "x87"},
    {.name = "sha512", .on = "avx2"},
    {.name = "sm3", .on = "avx"},
    {.name = "sm4", .on = "avx2"},
    {.name = "avxvnni", .on = "avx2"},
    {.name = "avxvnniint8", .on = "avx2"},
    {.name = "avxvnniint16", .on = "avx2"},
    {.name = "avxifma", .on = "avx2"},
    {.name = "avxneconvert", .on = "avx2"},
    {.name = "rtm"},
    {.name = "clflushopt"},
});

/* ....aarch64: the code generator is not told of them */
static constexpr auto arm_features = std::to_array<FeatureRow>({
    {.name = "neon"},
    {.name = "aes", .on = "neon"},
    {.name = "sha2", .on = "neon"},
    {.name = "sha3", .on = "sha2"},
    {.name = "crc"},
    {.name = "dotprod", .on = "neon"},
    {.name = "fp16", .on = "neon"},
    {.name = "i8mm"},
    {.name = "lse"},
    {.name = "rdm", .on = "neon"},
});

/* each row with those it is on top of, and theirs */
template <size_t N>
static consteval std::array<Features, N>
with_lower(const std::array<FeatureRow, N> &rows)
{
    std::array<Features, N> all{};
    for (size_t i = 0; i < N; i++) {
        all[i] = Features{1} << i;
        for (size_t k = 0; k < i; k++)
            if (rows[i].on == rows[k].name || rows[i].and_on == rows[k].name ||
                rows[i].and_on_too == rows[k].name)
                all[i] |= all[k];
    }
    return all;
}

static constexpr auto x86_closed = with_lower(x86_features);
static constexpr auto arm_closed = with_lower(arm_features);

template <size_t N>
static Features found_in(const std::array<FeatureRow, N> &rows,
                         const std::array<Features, N> &closed,
                         std::string_view name)
{
    for (size_t i = 0; i < N; i++)
        if (rows[i].name == name)
            return closed[i];
    return 0;
}

Features feature_named(std::string_view name, bool is_arm)
{
    if (is_arm)
        return found_in(arm_features, arm_closed, name);
    return found_in(x86_features, x86_closed, name);
}

void write_features(Features of, common::Owned<common::vector<char>> &out)
{
    for (size_t i = 0; i < x86_features.size(); i++) {
        if (!(of >> i & 1))
            continue;
        std::string_view name = x86_features[i].in_c;
        if (name.empty())
            name = x86_features[i].name;
        if (!out.empty())
            out.push_back(',');
        for (const char c : name)
            out.push_back(c);
    }
}

} // namespace rust

} // extern "C++"
