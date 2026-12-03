/* A local read and written at one offset with different widths (a union's
   members, std::optional's engaged byte copied as a word) is promoted to one
   variable: narrower stores merge into it, narrower loads truncate it. */
#include <stdio.h>
#include <stdint.h>

union U8 { uint64_t q; uint32_t d; uint16_t w; uint8_t b; int8_t sb; int32_t sd; };
union U4 { uint32_t d; uint16_t w; uint8_t b; int16_t sw; };

__attribute__((noinline)) uint64_t merge8(uint64_t x, uint8_t y, int n)
{
    U8 u;
    u.q = x;
    if (n & 1)
        u.b = y;
    if (n & 2)
        u.w = static_cast<uint16_t>(y * 257);
    if (n & 4)
        u.d = 0xdeadbeefu;
    return u.q;
}

__attribute__((noinline)) int64_t narrow8(uint64_t x, int which)
{
    U8 u;
    u.q = x;
    switch (which) {
    case 0: return u.b;
    case 1: return u.sb;
    case 2: return u.w;
    case 3: return u.d;
    default: return u.sd;
    }
}

__attribute__((noinline)) uint32_t merge4(uint32_t x, uint8_t y)
{
    U4 u;
    u.d = x;
    u.b = y;
    return u.d + static_cast<uint32_t>(u.sw);
}

__attribute__((noinline)) uint64_t loop(const uint8_t *p, int n)
{
    uint64_t s = 0;
    for (int i = 0; i < n; i++) {
        U8 u;
        u.q = 0x1111111111111111ull * static_cast<uint64_t>(i);
        u.b = p[i];
        s = s * 31 + u.q;
    }
    return s;
}

int main()
{
    uint64_t h = 0;
    for (int n = 0; n < 8; n++)
        h = h * 1000003 + merge8(0x0123456789abcdefull, 0x5a, n);
    for (int w = 0; w < 5; w++)
        h = h * 1000003 + static_cast<uint64_t>(narrow8(0xfedcba98f6e5d4c3ull, w));
    h = h * 1000003 + merge4(0x89abcdefu, 0x80);
    uint8_t bytes[7] = {1, 0xff, 3, 0x80, 5, 6, 7};
    h = h * 1000003 + loop(bytes, 7);
    printf("%llx\n", static_cast<unsigned long long>(h));
    return 0;
}
