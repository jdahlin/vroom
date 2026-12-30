//% requires arch=x86_64
//% flags -std=c++23 -fexceptions
/* [ext:clang_bit_int] a _BitInt wider than 128 bits: at run time and in a
   constant expression alike, checked against the identities its arithmetic
   has and against values clang gives. */
template <int N> using S = _BitInt(N);
template <int N> using U = unsigned _BitInt(N);

static int failures;
static void check(bool ok)
{
    if (!ok)
        failures++;
}

/* a number of many digits from a seed; the volatile word keeps it out of
   the optimizer's sight */
static volatile unsigned long long hidden = 0;
template <class T> constexpr T number(unsigned long long seed, bool runtime)
{
    T made = 0;
    unsigned long long x = seed;
    if (runtime)
        x += hidden;
    for (unsigned i = 0; i < sizeof(T) / 8; i++) {
        x = x * 6364136223846793005ull + 1442695040888963407ull;
        made = made << 63 << 1 | (T)(x ^ x >> 31);
    }
    return made;
}

template <class T> constexpr unsigned long long folded(T x)
{
    unsigned long long made = 0;
    for (unsigned i = 0; i < sizeof(T) / 8; i++) {
        made = made * 31 + (unsigned long long)x;
        x = x >> 63 >> 1;
    }
    return made;
}

struct Sums {
    unsigned long long value[24];
};

template <class T> constexpr Sums compute(bool runtime)
{
    Sums s{};
    int n = 0;
    T a = number<T>(1, runtime), b = number<T>(2, runtime) >> 70,
      c = number<T>(3, runtime);
    s.value[n++] = folded<T>(a + (b >> 2));
    s.value[n++] = folded<T>((a >> 1) - b);
    s.value[n++] = folded<T>((a >> 100) * (T)12345);
    s.value[n++] = folded<T>((b >> 60) * (c >> (sizeof(T) * 8 - 68)));
    s.value[n++] = folded<T>(a / b);
    s.value[n++] = folded<T>(a % b);
    s.value[n++] = folded<T>(b / (T)10);
    s.value[n++] = folded<T>(b % (T)1000003);
    s.value[n++] = folded<T>(a & c);
    s.value[n++] = folded<T>(a | c);
    s.value[n++] = folded<T>(a ^ c);
    s.value[n++] = folded<T>(~a);
    s.value[n++] = folded<T>(-(a >> 1));
    s.value[n++] = folded<T>(a << 0);
    s.value[n++] = folded<T>(a << 65);
    s.value[n++] = folded<T>(a >> 65);
    s.value[n++] = folded<T>(a >> 64);
    s.value[n++] = (a < c) | (a <= c) << 1 | (a > c) << 2 | (a >= c) << 3 |
                   (a == c) << 4 | (a != c) << 5 | (a == a) << 6 |
                   (a < b) << 7 | (b < a) << 8 | (a < a) << 9 | (a <= a) << 10;
    s.value[n++] = __builtin_bit_cast(unsigned long long, (double)b);
    s.value[n++] = __builtin_bit_cast(unsigned long long, (double)a);
    s.value[n++] = __builtin_bit_cast(unsigned, (float)(a >> (sizeof(T) * 8 - 100)));
    s.value[n++] = folded<T>((T)(double)(a >> 3));
    T d = a >> 1;
    d += 1;
    d -= b;
    ++d;
    d--;
    d ^= c;
    d >>= 3;
    s.value[n++] = folded<T>(d);
    s.value[n++] = (unsigned char)a + (short)b * 2 + (long long)c;
    if (a / b * b + a % b != a)
        s.value[0] = 0;
    return s;
}

template <class T> constexpr Sums bits(bool runtime)
{
    Sums s{};
    int n = 0;
    T a = number<T>(5, runtime);
    int width = 0;
    for (T x = (T)-1; x; x >>= 1)
        width++;
    int shifts[] = {0, 1, 63, 64, 65, 100, 128, width - 1};
    for (int by : shifts) {
        T x = a >> by, y = a << by;
        s.value[n] = __builtin_popcountg(x) + 1000ull * __builtin_clzg(x, -7) +
                     1000000ull * __builtin_ctzg(y, -9);
        s.value[n] = s.value[n] * 31 +
                     __builtin_stdc_rotate_left(a, by) %
                         (T)0xffffffffffffffffull;
        s.value[n] = s.value[n] * 31 +
                     __builtin_stdc_rotate_right(a, by) %
                         (T)0xffffffffffffffffull;
        n++;
    }
    s.value[n++] = __builtin_clzg((T)0, -7) + __builtin_ctzg((T)0, -9);
    T out = 0;
    s.value[n++] = __builtin_add_overflow(a, a, &out);
    s.value[n++] = folded(out);
    s.value[n++] = __builtin_sub_overflow(a >> 1, a, &out);
    s.value[n++] = folded(out);
    /* (clang's back end has no such multiplication) */
    s.value[n++] = __builtin_mul_overflow(a, a, &out);
    s.value[n++] = folded(out);
    s.value[n++] = __builtin_mul_overflow(a >> (width / 2 + 1), a >> width / 2,
                                          &out);
    s.value[n++] = folded(out);
    long narrow = 0;
    s.value[n++] = __builtin_add_overflow(a, 1, &narrow);
    s.value[n++] = narrow;
    s.value[n++] = __builtin_sub_overflow(a >> (width - 20), 1, &narrow);
    s.value[n++] = narrow;
    return s;
}

template <class T> static void compare_sums()
{
    constexpr Sums constant = compute<T>(false);
    Sums run = compute<T>(true);
    for (int i = 0; i < 24; i++) {
        check(constant.value[i] == run.value[i]);
    }
}
template <class T> static void compare_bits()
{
    constexpr Sums constant = bits<T>(false);
    Sums run = bits<T>(true);
    for (int i = 0; i < 24; i++) {
        check(constant.value[i] == run.value[i]);
    }
}

/* literals, printing's digits, the ends of a type */
constexpr U<256> most = ~(U<256>)0;
static_assert(most ==
              115792089237316195423570985008687907853269984665640564039457584007913129639935__uwb);
static_assert(0xffff'ffff'ffff'ffff'ffff'ffff'ffff'ffff'ffff__uwb >> 140 == 15);
static_assert(__is_same(decltype(1'000'000'000'000'000'000'000'000'000'000'000'000'000'000'000__wb),
                        S<151>));
static_assert(__is_same(decltype(0b1__uwb), U<1>));
constexpr S<200> least = -((S<200>)1 << 198) * 2;
static_assert(least < 0 && least + 1 > least);
static_assert((S<200>)(U<256>)((U<256>)1 << 199) == least);
static_assert((__int128)(least >> 100) == -((__int128)1 << 99));
static_assert(sizeof(S<200>) == 32 && sizeof(U<129>) == 24 &&
              alignof(U<129>) == 8);

template <U<256> V> struct Named {
    static constexpr U<256> value = V;
};
static_assert(Named<most>::value == most);
static_assert(!__is_same(Named<most>, Named<most - 1>));

static S<200> global = least + 5;
static const U<4096> large = ((U<4096>)1 << 4095) + 77;
struct Holder {
    char c;
    S<200> x;
    int after;
};
static Holder holder = {'a', -7, 3};

__attribute__((noinline)) static S<200> passed(int a, S<200> x, U<256> y,
                                               double d, S<129> z)
{
    return x + (S<200>)y + a + (int)d + z;
}
__attribute__((noinline)) static S<200> summed(int count, ...)
{
    __builtin_va_list list;
    __builtin_va_start(list, count);
    S<200> all = 0;
    for (int i = 0; i < count; i++)
        all += __builtin_va_arg(list, S<200>);
    __builtin_va_end(list);
    return all;
}
__attribute__((noinline)) static int chosen(U<256> x)
{
    switch (x) {
    case 0:
        return 1;
    case (U<256>)1 << 200:
        return 2;
    case ((U<256>)1 << 200) + 1:
        return 3;
    case most:
        return 4;
    }
    return 5;
}
static constexpr int folded_choice(U<256> x)
{
    switch (x) {
    case (U<256>)1 << 200:
        return 2;
    case ((U<256>)1 << 200) + 1:
        return 3;
    }
    return 5;
}
static_assert(folded_choice(((U<256>)1 << 200) + 1) == 3);

template <class F> static void floats()
{
    constexpr int powers[] = {1, 60, 127, 130, 190};
    for (int i : powers) {
        if (sizeof(F) == 4 && i > 127)
            continue;
        S<200> x = ((S<200>)1 << i) + (i & 1);
        x += (S<200>)hidden;
        F f = (F)x, g = (F)-x;
        check(f == -g && f > 0);
        F power = 1;
        for (int k = 0; k < i; k++)
            power *= 2;
        check(i == 1 ? f == 3 : (S<200>)f >> i == 1);
        if (i & 1 && i > 113)
            check(f == power);
        check((S<200>)power == (S<200>)1 << i);
        check((S<200>)-power == -((S<200>)1 << i));
        check((U<256>)power == (U<256>)1 << i);
    }
    check((S<200>)(F)-2.75 == -2 && (S<200>)(F)0.5 == 0 && (S<200>)(F)0 == 0);
}

int main()
{
    compare_sums<S<129>>();
    compare_sums<U<192>>();
    compare_sums<S<200>>();
    compare_sums<U<256>>();
    compare_sums<U<1024>>();
    compare_bits<U<129>>();
    compare_bits<U<192>>();
    compare_bits<U<255>>();
    compare_bits<U<256>>();
    compare_bits<U<1000>>();
    floats<float>();
    floats<double>();
    /* (clang's back end has no such conversions) */
    floats<long double>();
#ifndef _WIN32 /* (which has no __float128) */
    floats<__float128>();
#endif
    int one = 1 + (int)hidden;
    check(__builtin_bswapg((U<192>)one) == (U<192>)1 << 184);
    check(__builtin_bitreverseg((U<200>)one) == (U<200>)1 << 199);
    check(__builtin_bitreverseg((U<200>)6) == (U<200>)3 << 197);
    global -= 5;
    check(global == least);
    global = least + one;
    check(-global > 0 && !(global == 0) && global);
    check(large >> 4095 == 1 && (large & 0xff) == 77 &&
          __builtin_popcountg(large) == 5);
    U<4096> square = large - one;
    check(square * square == 76 * 76);
    check(square / 19 * 19 + square % 19 == square);
    holder.x *= 3;
    check(holder.x == -21 && holder.after == 3 && holder.c == 'a');
    check(passed(1, -5, 10, 2.5, -100) == -92);
    check(summed(2, (S<200>)1, (S<200>)-3) == -2);
    U<256> two_hundred = (U<256>)one << 200;
    check(chosen(two_hundred) == 2 && chosen(two_hundred + 1) == 3 &&
          chosen(two_hundred + 2) == 5 && chosen(most) == 4 && chosen(0) == 1);
    volatile S<200> observed = -9;
    observed = observed * one;
    observed += 4;
    check(observed == -5);
    U<200> wraps = 0;
    wraps -= one;
    check(wraps == ~(U<200>)0 && wraps > 0);
    wraps++;
    check(wraps == 0 && wraps++ == 0 && wraps == 1);
    S<200> *made = new S<200>(least);
    check(*made == least);
    delete made;
    try {
        throw (S<200>)-12;
    } catch (S<200> caught) {
        check(caught == -12);
    }
    return failures;
}
