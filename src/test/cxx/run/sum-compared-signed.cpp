/* Signed compares answered by the flags of the sum before them, at the ends of the range, where a
   wrong operand order or width shows (arch/x64/vir/folds.cpp: x64_vir_flags_are_of_result), and
   x + 1 > y made x >= y (vir/pass/simplify: compare_without_step). */
constexpr int INT_MAX = __INT_MAX__;
constexpr int INT_MIN = -INT_MAX - 1;
constexpr unsigned UINT_MAX = -1U;

[[gnu::noinline]] static int difference(int x, int y)
{
    x -= y;
    if (x > 0)
        return 1;
    return x;
}
[[gnu::noinline]] static int wrapped(unsigned x, unsigned y)
{
    x -= y;
    if (static_cast<int>(x) > 0)
        return 1;
    return static_cast<int>(x);
}
[[gnu::noinline]] static int low_half(long long x, long long y)
{
    x -= y;
    if (static_cast<int>(x) > 0)
        return 1;
    return static_cast<int>(x);
}
[[gnu::noinline]] static int negated(int x, int y)
{
    x = -y + x;
    if (x <= 0)
        return x;
    return 1;
}
[[gnu::noinline]] static int least(int x)
{
    x += INT_MIN;
    if (x > 0)
        return 1;
    return x;
}
[[gnu::noinline]] static bool above(int x, int y)
{
    return x + 1 > y;
}
[[gnu::noinline]] static bool low_less(long long x, int y)
{
    return static_cast<int>(x) < y;
}
/* the low half of a longer number in memory, of a sum with a carry, and of a masked one */
[[gnu::noinline]] static bool low_equal(const long long *x)
{
    return static_cast<int>(*x) == 42;
}
[[gnu::noinline]] static bool
low_carry(unsigned long long x, unsigned long long y, unsigned long long *sum)
{
    const unsigned long long z = x + y;
    *sum = z;
    return static_cast<unsigned>(z) < static_cast<unsigned>(x);
}
[[gnu::noinline]] static bool low_masked(const long long *x)
{
    return static_cast<int>(*x & -256LL) == 0;
}
[[gnu::noinline]] static unsigned char kept(unsigned char *c)
{
    *c = static_cast<unsigned char>(*c - (*c >> 8));
    return *c;
}

int main()
{
    if (difference(INT_MIN, 0) != INT_MIN || difference(-1, INT_MIN) != 1 ||
        difference(INT_MIN, -1) != INT_MIN + 1 || difference(3, 3) != 0)
        return 1;
    if (wrapped(1U << 31, 1) != 1 || wrapped(0, 1) != -1 ||
        wrapped(INT_MAX, UINT_MAX) != INT_MIN)
        return 2;
    if (low_half(0x80000000LL, 1) != 1 ||
        low_half(0x7fffffffLL, -1) != INT_MIN ||
        low_half(0x100000000LL, 0) != 0 || low_half(0x1ffffffffLL, 0) != -1)
        return 3;
    if (negated(5, 4) != 1 || negated(4, 5) != -1 ||
        negated(-1, INT_MAX) != INT_MIN)
        return 4;
    if (least(0) != INT_MIN || least(INT_MAX) != -1)
        return 5;
    if (!above(4, 4) || above(3, 4) || !above(INT_MAX - 1, INT_MAX - 1))
        return 6;
    if (!low_less(0x100000001LL, 2) || low_less(0x7fffffffLL, INT_MIN) ||
        !low_less(0x80000000LL, 0))
        return 7;
    const long long high = 0x10000002aLL;
    unsigned long long sum = 0;
    if (!low_equal(&high) || !low_masked(&high))
        return 9;
    if (!low_carry(0xffffffffULL, 1, &sum) || sum != 0x100000000ULL ||
        low_carry(~0ULL << 32, 1ULL << 32, &sum))
        return 10;
    unsigned char c = 255;
    if (kept(&c) != 255 || c != 255)
        return 8;
    return 0;
}
