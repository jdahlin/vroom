/* vtest: ok 0 */
/* the 128-bit helpers of libvcc.a (what libgcc's __divti3 and its relatives
 * would be): division, remainder and conversions to floating point. */
#include <stdlib.h>

__attribute__((noinline)) static __int128 divide(__int128 a, __int128 b)
{
    return a / b;
}

__attribute__((noinline)) static __int128 remainder_(__int128 a, __int128 b)
{
    return a % b;
}

__attribute__((noinline)) static unsigned __int128 udivide(unsigned __int128 a,
                                                           unsigned __int128 b)
{
    return a / b;
}

__attribute__((noinline)) static unsigned __int128 uremainder(unsigned __int128 a,
                                                              unsigned __int128 b)
{
    return a % b;
}

__attribute__((noinline)) static double to_double(__int128 a)
{
    return (double)a;
}

__attribute__((noinline)) static double uto_double(unsigned __int128 a)
{
    return (double)a;
}

int main(void)
{
    __int128 big = ((__int128)0x123456789abcdefLL << 64) | 0xfedcba9876543210ULL;
    __int128 mid = ((__int128)0x1234LL << 64) | 0x5678;

    if (divide((__int128)1000000000000000000ULL * 1000000, 1000000000000LL) !=
        1000000000000LL)
        return 1;
    if (divide(big, mid) * mid + remainder_(big, mid) != big)
        return 2;
    if (divide(-big, mid) != -divide(big, mid))
        return 3;
    if (remainder_(-big, mid) != -remainder_(big, mid))
        return 4;
    if (udivide((unsigned __int128)1000000000000000000ULL * 1000, 1000) != 1000000000000000000ULL)
        return 5;
    if (uremainder(((unsigned __int128)7 << 100) + 5, (unsigned __int128)1 << 100) != 5)
        return 6;
    if (to_double((__int128)1 << 100) != 1267650600228229401496703205376.0)
        return 7;
    if (to_double(-((__int128)1 << 70)) != -1180591620717411303424.0)
        return 8;
    if (uto_double((unsigned __int128)1 << 127) != 170141183460469231731687303715884105728.0)
        return 9;
    return 0;
}
