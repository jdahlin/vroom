/* cxx-run-flags: -std=c++20 -fsema2 */
/* [ext:clang_bit_int]: the operators of _BitInt of widths no machine
   integer has, narrow and wide, computed at run time on values read from a
   volatile and compared with the same operators' constant evaluation */
typedef _BitInt(7) s7;
typedef unsigned _BitInt(10) u10;
typedef _BitInt(33) s33;
typedef _BitInt(65) s65;
typedef unsigned _BitInt(100) u100;
typedef _BitInt(128) s128;

volatile int seed = 1000003;

template <class T> constexpr T mixed(T a, T b)
{
    T x = a;
    x += b;
    x -= 3;
    x *= b;
    x /= b;
    x %= 11;
    T y = a;
    y <<= 5;
    y >>= 2;
    y &= b;
    y |= a;
    y ^= b;
    T z = a;
    T before = z++;
    T after = ++z;
    z--;
    --z;
    return x + y + before + after + z + (a & b) + (a | b) + (a ^ b) + ~a +
           +a + a / b + a % b + (a >> 3) + (b << 1) + (a < b) + (a >= b) +
           (a == b) + !a + (a ? b : a);
}

template <class T> int differs(long long a, long long b)
{
    int s = seed;
    constexpr int known = 1000003;
    T x = static_cast<T>(s * a), y = static_cast<T>(b);
    const T expected = mixed<T>(static_cast<T>(known * a), static_cast<T>(b));
    return mixed<T>(x, y) != expected;
}

static_assert(mixed<u10>(5, 3) == mixed<u10>(5, 3));
static_assert(static_cast<u100>(-1) >> 99 == 1);
static_assert((static_cast<u100>(1) << 99) >> 99 == 1);
static_assert(static_cast<u100>(-1) + static_cast<u100>(1) == 0);
static_assert(static_cast<s65>(-1) >> 64 == -1);

int main()
{
    int n = 0;
    n += differs<s7>(1, 3);
    n += differs<u10>(7, 500);
    n += differs<s33>(1, -7);
    n += differs<s65>(1000, -13);
    n += differs<u100>(-5, 12345);
    n += differs<s128>(-123456, 99);
    /* what wraps, in its own width */
    int s = seed;
    u10 small = static_cast<u10>(s);
    n += static_cast<int>(small) != 1000003 % 1024;
    small += 1000;
    n += static_cast<int>(small) != (1000003 + 1000) % 1024;
    s7 signed_one = static_cast<s7>(s);
    signed_one += 1000;
    n += static_cast<int>(signed_one) != static_cast<s7>(1000003 + 1000);
    u100 top = static_cast<u100>(-s);
    n += static_cast<unsigned long long>(top >> 64) != 0xfffffffffULL;
    n += sizeof(small + signed_one) != 2;
    return n;
}
