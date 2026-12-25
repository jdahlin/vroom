/*
 * vtest --check hashes: the hash functions of the tree are common/hash.h's
 * (common/digest.h's for a digest).
 *
 * On the text without comments and literals, what one written by hand has: the
 * multiplier, the seed or the increment of a known one (FNV-1a, xxHash,
 * MurmurHash, the golden ratio, splitmix64), however the number is written.
 * A file that has to have one is in `exceptions`, with how many such numbers it
 * has and why.
 */
#include <algorithm>
#include <array>
#include <string_view>
#include "common/format.h"
#include "source-check.h"

namespace vtest_check
{

namespace
{

constexpr std::array exceptions = {
    Exception{.path = "src/bin/vtest/check-hashes.cpp",
              .places = 19,
              .why = "the numbers looked for"},
    Exception{.path = "src/bin/vtest/check.cpp",
              .places = 1,
              .why = "the seed of xorshift64, for tests in a random order"},
    Exception{.path = "src/bin/vtest/suite-vlink-pe-bad.cpp",
              .places = 1,
              .why = "the seed of xorshift64: its inputs stay the same"},
    Exception{.path = "src/common/digest-xxh3.cpp",
              .places = 6,
              .why = "a digest, XXH3"},
    Exception{.path = "src/common/intern.cpp",
              .places = 2,
              .why = "the identifier table's, on the CPU's crc32c"},
    Exception{.path = "src/include/common/intern.h",
              .places = 1,
              .why = "the identifier table's, on the CPU's crc32c"},
};

constexpr std::array<uint64_t, 19> numbers = {
    /* FNV: the primes and the seeds */
    16777619, 2166136261, 1099511628211, 14695981039346656037ull,
    1469598103934665603,
    /* the golden ratio, in 32 and 64 bits */
    0x9e3779b1, 0x9e3779b9, 0x9e3779b97f4a7c15, 0x9e3779b185ebca87,
    /* xxHash */
    0x85ebca77, 0xc2b2ae3d, 0xc2b2ae3d27d4eb4f, 0x165667b19e3779f9,
    0xd6e8feb86659fd93,
    /* MurmurHash 3 and splitmix64 */
    0xff51afd7ed558ccd, 0xc4ceb9fe1a85ec53, 0xbf58476d1ce4e5b9,
    0x94d049bb133111eb, 0x632be59bd9b4e019};

/* the value of the integer literal [p, end), its suffix left out */
uint64_t literal_value(const char *p, const char *end)
{
    uint64_t base = 10, value = 0;
    if (end - p > 2 && p[0] == '0' && (p[1] | 0x20) == 'x') {
        base = 16;
        p += 2;
    }
    for (; p < end; p++) {
        if (*p == '\'')
            continue;
        const auto digit = static_cast<uint64_t>(common::hex_digit_value(*p));
        if (digit >= base)
            break;
        value = value * base + digit;
    }
    return value;
}

void find(const char *text, const char *end, common::vector<size_t> *places)
{
    for (const char *p = text; p < end; p++) {
        if (!is_word(*p))
            continue;
        const char *stop = word_end(p, end);
        if (*p >= '0' && *p <= '9') {
            while (stop < end && *stop == '\'')
                stop = word_end(stop + 1, end);
            if (std::ranges::find(numbers, literal_value(p, stop)) !=
                numbers.end())
                places->push_back(static_cast<size_t>(p - text));
        }
        p = stop - 1;
    }
}

int run_hashes(Context &c)
{
    return refuse_code(
        c, {.name = "hashes",
            .source = "check-hashes.cpp",
            .header = "src/include/common/hash.h",
            .what = "of a hash function written by hand",
            .instead = "use common/hash.h (hash_bytes, hash_u64, "
                       "hash_combine, hash_fnv1a, splitmix64)",
            .exceptions = common::vspan(exceptions.data(), exceptions.size()),
            .find = find});
}

Check hashes = {.name = "hashes",
                .about = "no hash function but common/hash.h's",
                .run = run_hashes};
CheckRegistration hashes_registration(&hashes);

} // namespace

} // namespace vtest_check
