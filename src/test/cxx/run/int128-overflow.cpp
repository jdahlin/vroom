// __builtin_{add,sub,mul}_overflow of __int128 and unsigned __int128, and an
// __int128 array index: against a reference that does not use them
typedef __int128 Int128;
typedef unsigned __int128 UInt128;

constexpr UInt128 make(unsigned long long high, unsigned long long low)
{
    return static_cast<UInt128>(high) << 64 | low;
}

constexpr UInt128 values[] = {
    0, 1, 2, 3, make(0, ~0ull), make(1, 0), make(1, 1), make(~0ull, ~0ull),
    make(~0ull, 0), make(~0ull, ~0ull - 1), make(1ull << 63, 0),
    make(~0ull >> 1, ~0ull), make(1ull << 63, 1), make(1ull << 62, 0),
    make(0, 1ull << 63), make(0, 1ull << 32),
    make(0x123456789abcdefull, 0xfedcba9876543210ull)};
constexpr int count = sizeof values / sizeof *values;

volatile int zero;

/* the reference, without the builtins: signs, and a division for products */
bool same(UInt128 a, UInt128 b)
{
    UInt128 sign = static_cast<UInt128>(1) << 127;
    UInt128 r = 0;
    bool over = __builtin_add_overflow(a, b, &r);
    if (r != a + b || over != (a + b < a))
        return false;
    over = __builtin_sub_overflow(a, b, &r);
    if (r != a - b || over != (a < b))
        return false;
    over = __builtin_mul_overflow(a, b, &r);
    if (r != a * b || over != (a && (a * b) / a != b))
        return false;
    Int128 x = static_cast<Int128>(a), y = static_cast<Int128>(b), s = 0;
    over = __builtin_add_overflow(x, y, &s);
    if (static_cast<UInt128>(s) != a + b ||
        over != !!(~(a ^ b) & (a ^ (a + b)) & sign))
        return false;
    over = __builtin_sub_overflow(x, y, &s);
    if (static_cast<UInt128>(s) != a - b ||
        over != !!((a ^ b) & (a ^ (a - b)) & sign))
        return false;
    over = __builtin_mul_overflow(x, y, &s);
    UInt128 mx = a, my = b;
    if (x < 0)
        mx = 0 - a;
    if (y < 0)
        my = 0 - b;
    UInt128 limit = sign - 1;
    if ((x < 0) != (y < 0))
        limit = sign;
    return static_cast<UInt128>(s) == a * b &&
           over == (my && mx > limit / my);
}

__attribute__((noinline)) int element(const int *p, Int128 i) { return p[i]; }

int main()
{
    for (int i = 0; i < count; i++)
        for (int j = 0; j < count; j++)
            if (!same(values[i + zero], values[j + zero]))
                return 1;
    int four[4] = {10, 11, 12, 13};
    if (element(four + 2, -1) != 11 || element(four, 3) != 13)
        return 3;
    return 0;
}
