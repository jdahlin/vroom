/* cxx-run-flags: -std=c++20 -fsema2 */
/* [ext:clang_bit_int]: the __wb literals, constant evaluation, and the
   generic builtins, at run time as in constant expressions */
typedef unsigned _BitInt(10) u10;
typedef _BitInt(10) s10;
typedef _BitInt(65) s65;
typedef unsigned _BitInt(100) u100;

static_assert(__is_same(decltype(100__wb), _BitInt(8)));
static_assert(__is_same(decltype(100__uwb), unsigned _BitInt(7)));
static_assert(__is_same(decltype(0__wb), _BitInt(2)));
static_assert(sizeof(3000__wb) == 2);
static_assert(__builtin_popcountg(static_cast<u100>(-1)) == 100);
static_assert(__builtin_clzg(static_cast<u100>(1)) == 99);
static_assert(__builtin_ctzg(static_cast<u100>(1) << 70) == 70);

volatile long long seed = 693;

template <class T> constexpr unsigned long long overflows(long long a, long long b)
{
    T r{};
    int i = 0;
    unsigned long long out = 0;
    out = out * 8 + __builtin_add_overflow(static_cast<T>(a), static_cast<T>(b),
                                           &r);
    out = out * 8191 + static_cast<long long>(r);
    out = out * 8 + __builtin_sub_overflow(static_cast<T>(a), static_cast<T>(b),
                                           &r);
    out = out * 8191 + static_cast<long long>(r);
    out = out * 8 + __builtin_mul_overflow(static_cast<T>(a), static_cast<T>(b),
                                           &r);
    out = out * 8191 + static_cast<long long>(r);
    out = out * 8 + __builtin_add_overflow(a, b, &r);
    out = out * 8191 + static_cast<long long>(r);
    out = out * 8 + __builtin_mul_overflow(static_cast<T>(a), b, &i);
    return out * 8191 + i;
}

constexpr int counts(long long s)
{
    u10 a = static_cast<u10>(s);
    u100 c = static_cast<u100>(s);
    return __builtin_popcountg(a) + 100 * __builtin_popcountg(c) +
           10000 * (__builtin_clzg(a) + __builtin_clzg(c)) +
           10000000 * __builtin_ctzg(static_cast<u100>(c << 70)) +
           __builtin_clzg(static_cast<u10>(0), -1) +
           __builtin_ctzg(static_cast<u100>(0), -2);
}

int main()
{
    int n = 0;
    long long s = seed;
    constexpr long long k = 693;
    n += counts(s) != counts(k);
    constexpr unsigned long long first = overflows<u10>(k, 500);
    constexpr unsigned long long second = overflows<s10>(-500, -k);
    constexpr unsigned long long third = overflows<s65>(k << 52, 4000);
    constexpr unsigned long long fourth = overflows<u100>(-k, k);
    n += overflows<u10>(s, 500) != first;
    n += overflows<s10>(-500, -s) != second;
    n += overflows<s65>(s << 52, 4000) != third;
    n += overflows<u100>(-s, s) != fourth;
    auto literal = 100__wb;
    n += literal + static_cast<int>(s) != 793;
    double d = static_cast<double>(s);
    n += static_cast<s65>(d * 2.5) != 1732;
    n += static_cast<double>(static_cast<u100>(s)) != 693.0;
    return n;
}
