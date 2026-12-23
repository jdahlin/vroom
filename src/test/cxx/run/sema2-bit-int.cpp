/* cxx-run-flags: -std=c++20 -fsema2 */
/* [ext:clang_bit_int]: a _BitInt(N) is not promoted: its arithmetic is in N
   bits.  N of a machine integer's width lowers to it; its name is mangled
   with DB N _ */
typedef _BitInt(8) s8;
typedef unsigned _BitInt(8) u8;
typedef unsigned _BitInt(16) u16;
typedef unsigned _BitInt(32) u32;
typedef _BitInt(64) s64;

static int volatile seed = 100;

u8 sum(u8 a, u8 b)
{
    return a + b;
}
int narrow(u16 a)
{
    return a * a;
}
s64 wide(s64 a, s64 *out)
{
    *out = a * a;
    return *out + a;
}

int main()
{
    int n = 0;
    u8 a = seed, b = 200;
    n += sum(a, b) != 44;
    n += static_cast<int>(sum(a, b)) != 44;
    s8 c = seed;
    c += static_cast<s8>(100);
    n += c != -56;
    n += narrow(static_cast<u16>(seed * 3)) != (90000 & 0xffff);
    u32 d = seed;
    n += static_cast<u32>(d - static_cast<u32>(101)) / static_cast<u32>(2) !=
         2147483647;
    s64 big = 0;
    n += wide(seed, &big) != 10100;
    n += big != 10000;
    n += sizeof(a + b) != 1;
    return n;
}
