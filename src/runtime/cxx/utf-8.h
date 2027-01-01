// UTF-8, for the wide streams.
#pragma once

namespace std
{
inline namespace __v1
{

// how many bytes c needs, written to p; 0 when it is no character
inline int encode_utf8(char32_t c, char *p)
{
    if (c < 0x80) {
        p[0] = static_cast<char>(c);
        return 1;
    }
    const int n = c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
    if (c > 0x10ffff || (c >= 0xd800 && c < 0xe000))
        return 0;
    for (int i = n - 1; i; --i, c >>= 6)
        p[i] = static_cast<char>(0x80 | (c & 0x3f));
    p[0] = static_cast<char>((0xf00 >> n & 0xff) | c);
    return n;
}
// how many bytes the character at p has; 0 when it is none, and -1 when its end is not before end
inline int decode_utf8(const char *p, const char *end, char32_t &c)
{
    const unsigned char first = static_cast<unsigned char>(*p);
    if (first < 0x80) {
        c = first;
        return 1;
    }
    const int n = first >= 0xf0 ? 4 : first >= 0xe0 ? 3 : 2;
    if (first < 0xc2 || first > 0xf4)
        return 0;
    c = first & (0xff >> (n + 1));
    for (int i = 1; i != n; ++i) {
        if (p + i == end)
            return -1;
        const unsigned char next = static_cast<unsigned char>(p[i]);
        if (next >> 6 != 2)
            return 0;
        c = c << 6 | (next & 0x3f);
    }
    if ((n == 3 && c < 0x800) || (n == 4 && c < 0x10000) || c > 0x10ffff ||
        (c >= 0xd800 && c < 0xe000))
        return 0;
    return n;
}

} // namespace __v1
} // namespace std
