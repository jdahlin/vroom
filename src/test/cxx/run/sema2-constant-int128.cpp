/* [ext:gnu_int128], [expr.const]: __int128 in constant evaluation, all 128
   bits of it, and static data of its values */
typedef unsigned __int128 u128;
typedef __int128 i128;

constexpr u128 one = 1;
extern const u128 shifted;
const u128 shifted = one * 3 << 100;
struct Pair {
    u128 wide;
    int narrow;
};
extern const Pair pair;
const Pair pair = {~u128(0) - 5, 2};

static_assert(static_cast<i128>(one << 127) < 0 && one << 127 >> 127 == 1);
static_assert(-static_cast<i128>(5) % 3 == -2);

constexpr u128 power(int n)
{
    u128 result = 1;
    while (n--)
        result *= 10;
    return result;
}
static_assert(power(38) / power(20) == 1000000000000000000ull);

constexpr int digits(u128 value)
{
    int count = 0;
    do
        count++;
    while (value /= 10);
    return count;
}
static_assert(digits(~u128(0)) == 39);

constexpr u128 carried()
{
    u128 x = ~0ull;
    u128 before = x++;
    return x - before + (x >> 64);
}
static_assert(carried() == 2);

static_assert(static_cast<double>(one << 100) == 0x1p100);
static_assert(static_cast<u128>(0x1p100) == one << 100);
static_assert(static_cast<float>((one << 90) + 1) == 0x1p90f);

struct Halves {
    unsigned long low, high;
};

int main()
{
    Halves a = __builtin_bit_cast(Halves, shifted);
    Halves b = __builtin_bit_cast(Halves, pair.wide);
    if (a.low != 0 || a.high != 3ul << 36)
        return 1;
    if (b.low != ~5ul || b.high != ~0ul || pair.narrow != 2)
        return 2;
    return 0;
}
