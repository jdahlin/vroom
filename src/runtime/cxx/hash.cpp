// The hash of a string's bytes: eight at a time, each mixed in by a multiplication whose two halves are joined.
#include <__v/string_view.h>

namespace std
{
inline namespace __v1
{

static unsigned long long mix(unsigned long long a, unsigned long long b)
{
    const unsigned __int128 product = static_cast<unsigned __int128>(a) * b;
    return static_cast<unsigned long long>(product) ^
           static_cast<unsigned long long>(product >> 64);
}
static unsigned long long word_at(const unsigned char *p)
{
    unsigned long long word;
    __builtin_memcpy(&word, p, sizeof word);
    return word;
}

size_t __hash_bytes(const void *bytes, size_t length) noexcept
{
    // (odd, half of the bits set: digits of the golden ratio and of pi)
    static constexpr unsigned long long first = 0x9e3779b97f4a7c15,
                                        second = 0x243f6a8885a308d3;
    const auto *p = static_cast<const unsigned char *>(bytes);
    unsigned long long hash = length * first;
    size_t left = length;
    for (; left > 8; left -= 8, p += 8)
        hash = mix(hash ^ word_at(p), first);
    unsigned long long last = 0;
    if (length >= 8) { // (the last eight, some of them for a second time)
        last = word_at(p + left - 8);
    } else {
        for (size_t i = 0; i != left; ++i)
            last |= static_cast<unsigned long long>(p[i]) << (8 * i);
    }
    return mix(hash ^ last, second);
}

} // namespace __v1
} // namespace std
