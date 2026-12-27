//% xfail when=os:darwin bug=T-darwin-vtest
/* [bit.cast]/2 in constant evaluation: classes (members only), arrays,
   128-bit integers and long double (x87 80-bit or binary128) byte by byte,
   little-endian (llvm-libc's UInt<128> <-> __uint128_t and
   FPBits<long double>::get_val() in V8's ieee754.cc) */
struct A2 { unsigned long long d[2]; };
struct UI { A2 val; };
constexpr unsigned __int128 w = (static_cast<unsigned __int128>(5) << 64) | 7;
constexpr A2 a = __builtin_bit_cast(A2, w);
static_assert(a.d[0] == 7 && a.d[1] == 5);
constexpr unsigned __int128 back = __builtin_bit_cast(unsigned __int128, a);
static_assert(back == w);
constexpr UI u = __builtin_bit_cast(UI, w);
static_assert(u.val.d[1] == 5);
struct P { unsigned int x; unsigned short y; unsigned short z; };
constexpr P p = __builtin_bit_cast(P, 0x0001000200000003ull);
static_assert(p.x == 3 && p.y == 2 && p.z == 1);
constexpr double dd = __builtin_bit_cast(double, A2{{0x3ff0000000000000ull, 0}}.d[0]);
static_assert(dd == 1.0);
struct F2 { float a, b; };
constexpr F2 f2 = __builtin_bit_cast(F2, 0x400000003f800000ull);
static_assert(f2.a == 1.0f && f2.b == 2.0f);
constexpr unsigned __int128 ld_bits(unsigned exponent, unsigned long long high_fraction)
{
#if __LDBL_MANT_DIG__ == 64
    return (static_cast<unsigned __int128>(exponent) << 64) | high_fraction;
#else
    return (static_cast<unsigned __int128>(exponent) << 112) |
           (static_cast<unsigned __int128>(high_fraction & 0x7fffffffffffffffull) << 49);
#endif
}
#if __LDBL_MANT_DIG__ == 64 || __LDBL_MANT_DIG__ == 113
constexpr long double two = __builtin_bit_cast(long double, ld_bits(0x4000, 0x8000000000000000ull));
static_assert(two == 2.0L);
constexpr long double m = __builtin_bit_cast(long double, ld_bits(0xbffe, 0xc000000000000000ull));
static_assert(m == -0.75L);
#endif
constexpr unsigned char input[] = {0xCA, 0xFE, 0xBA, 0xBE};
static_assert(__builtin_bit_cast(unsigned, input) == 0xBEBAFECA);
template <class To, class From> constexpr To bc(const From &from) { return __builtin_bit_cast(To, from); }
static_assert(bc<unsigned>(input) == 0xBEBAFECA);
unsigned from_array(const unsigned char (&a)[4]) { return __builtin_bit_cast(unsigned, a); }
struct Base { unsigned x; };
struct Derived : Base { unsigned y; };
struct Pair { unsigned x, y; };
constexpr Derived derived = {{1}, 2};
constexpr Pair pair = bc<Pair>(derived);
static_assert(pair.x == 1 && pair.y == 2);
constexpr Derived again = bc<Derived>(pair);
static_assert(again.x == 1 && again.y == 2);
#if __LDBL_MANT_DIG__ == 64 || __LDBL_MANT_DIG__ == 113
long double run(unsigned __int128 b) { return __builtin_bit_cast(long double, b); }
#endif
int main()
{
#if __LDBL_MANT_DIG__ == 64 || __LDBL_MANT_DIG__ == 113
    if (run(ld_bits(0x4000, 0x8000000000000000ull)) != two)
        return 1;
#endif
    unsigned char bytes[4] = {1, 2, 3, 4};
    if (from_array(bytes) != 0x04030201)
        return 2;
    return 0;
}
