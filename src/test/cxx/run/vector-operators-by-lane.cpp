/* cxx-run-flags: -std=c++20 */
/* [ext:gnu_vector_size] every operator of vectors of 4 to 32 bytes and of every lane, and
   __builtin_convertvector between them, against the same computed one lane at a time.  An operand is
   a vector, or a scalar in every lane; counts are known when compiling or not. */
extern "C" int printf(const char *, ...);
template <class T, int N> struct Vec {
    using type [[gnu::vector_size(N * sizeof(T))]] = T;
};
template <class T, int N> using V = typename Vec<T, N>::type;
template <class T> inline constexpr bool is_float = false;
template <> inline constexpr bool is_float<float> = true;
template <> inline constexpr bool is_float<double> = true;
template <class T> inline constexpr bool is_signed = T(-1) < T(0);

static int failures;
static unsigned long long state = 0x9e3779b97f4a7c15ull;
static unsigned long long next()
{
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return state;
}
template <class T> static T value()
{
    if constexpr (is_float<T>)
        return (T)((long long)(next() % 2001) - 1000) / 8;
    else if (next() % 4 == 0) /* the ends of the range */
        return (T)(next() % 3 - 1 + (is_signed<T> ? 1ull << (sizeof(T) * 8 - 1) : 0));
    else
        return (T)next();
}
template <class A, class B, class W>
static void check(const char *what, int n, int size, const A &got, const B &want, W)
{
    for (int i = 0; i < n; i++)
        if (got[i] != (W)want[i]) {
            printf("%s: %d lanes of %d bytes, lane %d\n", what, n, size, i);
            failures++;
            return;
        }
}
#define OPERATOR(NAME, OP)                                                                         \
    template <class X> struct NAME {                                                               \
        template <class Y> __attribute__((noinline)) static auto two(X a, Y b) { return a OP b; }  \
    };
OPERATOR(Add, +)
OPERATOR(Sub, -)
OPERATOR(Mul, *)
OPERATOR(Div, /)
OPERATOR(And, &)
OPERATOR(Or, |)
OPERATOR(Xor, ^)
OPERATOR(Shl, <<)
OPERATOR(Shr, >>)
OPERATOR(Eq, ==)
OPERATOR(Ne, !=)
OPERATOR(Lt, <)
OPERATOR(Le, <=)
OPERATOR(Gt, >)
OPERATOR(Ge, >=)
template <class X> __attribute__((noinline)) static X negated(X a) { return -a; }
template <class X> __attribute__((noinline)) static X inverted(X a) { return ~a; }
template <class X> __attribute__((noinline)) static X cleared(X a, X b) { return a & ~b; }
template <class X> __attribute__((noinline)) static X filled(X a, X b) { return ~a | b; }
template <class X> __attribute__((noinline)) static X down_known(X a) { return a >> 3; }
template <class X> __attribute__((noinline)) static X up_known(X a) { return a << 5; }
template <class X> __attribute__((noinline)) static X down_whole(X a) { return a >> 0; }
template <class X> __attribute__((noinline)) static X least(X a, X b)
{
    return __builtin_elementwise_min(a, b);
}
template <class X> __attribute__((noinline)) static X greatest(X a, X b)
{
    return __builtin_elementwise_max(a, b);
}
template <class X> __attribute__((noinline)) static X more(X a, X b)
{
    return __builtin_elementwise_add_sat(a, b);
}
template <class X> __attribute__((noinline)) static X less(X a, X b)
{
    return __builtin_elementwise_sub_sat(a, b);
}
template <class T> static T clamped(bool subtract, T a, T b)
{
    T r;
    bool out = subtract ? __builtin_sub_overflow(a, b, &r) : __builtin_add_overflow(a, b, &r);
    if (!out)
        return r;
    if constexpr (is_signed<T>)
        return a < 0 ? (T)(1ull << (sizeof(T) * 8 - 1)) : (T)((1ull << (sizeof(T) * 8 - 1)) - 1);
    else
        return subtract ? 0 : (T)-1;
}

#define BOTH(NAME, OP, B, s)                                                                       \
    {                                                                                              \
        for (int i = 0; i < N; i++)                                                                \
            want[i] = (T)(a[i] OP B[i]);                                                           \
        check(#NAME, N, size, NAME<X>::template two<X>(a, B), want, T());                          \
        for (int i = 0; i < N; i++)                                                                \
            want[i] = (T)(a[i] OP s);                                                              \
        check(#NAME " by a scalar", N, size, NAME<X>::template two<T>(a, s), want, T());           \
    }
#define ORDER(NAME, OP)                                                                            \
    {                                                                                              \
        /* (a char may be unsigned, whose lanes are 255 then) */                                   \
        decltype(NAME<X>::template two<X>(a, b)) all;                                              \
        for (int i = 0; i < N; i++)                                                                \
            all[i] = -(a[i] OP b[i]);                                                              \
        check(#NAME, N, size, NAME<X>::template two<X>(a, b), all, 0);                             \
    }
template <class T, int N> static void operators()
{
    using X = V<T, N>;
    constexpr int size = sizeof(T);
    for (int round = 0; round < 12; round++) {
        X a, b, counts;
        T want[N];
        for (int i = 0; i < N; i++) {
            a[i] = value<T>();
            b[i] = next() % 3 ? value<T>() : a[i];
            counts[i] = (T)(next() % (size * 8));
            if (is_float<T> && b[i] == 0)
                b[i] = 1;
        }
        T s = b[0], count = counts[0];
        ORDER(Eq, ==)
        ORDER(Ne, !=)
        ORDER(Lt, <)
        ORDER(Le, <=)
        ORDER(Gt, >)
        ORDER(Ge, >=)
        for (int i = 0; i < N; i++)
            want[i] = a[i] < b[i] ? a[i] : b[i];
        check("min", N, size, least(a, b), want, T());
        for (int i = 0; i < N; i++)
            want[i] = a[i] > b[i] ? a[i] : b[i];
        check("max", N, size, greatest(a, b), want, T());
        if constexpr (is_float<T>) {
            BOTH(Add, +, b, s)
            BOTH(Sub, -, b, s)
            BOTH(Mul, *, b, s)
            BOTH(Div, /, b, s)
            for (int i = 0; i < N; i++)
                want[i] = -a[i];
            check("negated", N, size, negated(a), want, T());
        } else {
            using U = unsigned long long;
            T ua[N], ub[N];
            for (int i = 0; i < N; i++)
                ua[i] = a[i], ub[i] = b[i];
#define WRAPS(NAME, OP)                                                                            \
    for (int i = 0; i < N; i++)                                                                    \
        want[i] = (T)((U)ua[i] OP(U) ub[i]);                                                       \
    check(#NAME, N, size, NAME<X>::template two<X>(a, b), want, T());                              \
    for (int i = 0; i < N; i++)                                                                    \
        want[i] = (T)((U)ua[i] OP(U) s);                                                           \
    check(#NAME " by a scalar", N, size, NAME<X>::template two<T>(a, s), want, T());
            WRAPS(Add, +)
            WRAPS(Sub, -)
            WRAPS(Mul, *)
            WRAPS(And, &)
            WRAPS(Or, |)
            WRAPS(Xor, ^)
            BOTH(Shr, >>, counts, count)
            for (int i = 0; i < N; i++)
                want[i] = (T)((U)a[i] << counts[i]);
            check("Shl", N, size, Shl<X>::template two<X>(a, counts), want, T());
            for (int i = 0; i < N; i++)
                want[i] = (T)((U)a[i] << count);
            check("Shl by a scalar", N, size, Shl<X>::template two<T>(a, count), want, T());
            for (int i = 0; i < N; i++)
                want[i] = (T)(0 - (U)a[i]);
            check("negated", N, size, negated(a), want, T());
            for (int i = 0; i < N; i++)
                want[i] = (T)~a[i];
            check("inverted", N, size, inverted(a), want, T());
            for (int i = 0; i < N; i++)
                want[i] = (T)(a[i] & ~b[i]);
            check("cleared", N, size, cleared(a, b), want, T());
            for (int i = 0; i < N; i++)
                want[i] = (T)(~a[i] | b[i]);
            check("filled", N, size, filled(a, b), want, T());
            for (int i = 0; i < N; i++)
                want[i] = (T)(a[i] >> 3);
            check("down by 3", N, size, down_known(a), want, T());
            for (int i = 0; i < N; i++)
                want[i] = (T)((U)a[i] << 5);
            check("up by 5", N, size, up_known(a), want, T());
            check("down by 0", N, size, down_whole(a), a, T());
            for (int i = 0; i < N; i++)
                want[i] = clamped<T>(false, a[i], b[i]);
            check("more", N, size, more(a, b), want, T());
            for (int i = 0; i < N; i++)
                want[i] = clamped<T>(true, a[i], b[i]);
            check("less", N, size, less(a, b), want, T());
        }
    }
}
template <class To, class From, int N> __attribute__((noinline)) static V<To, N> converted(V<From, N> x)
{
    return __builtin_convertvector(x, V<To, N>);
}
template <class To, class From, int N> static void conversion()
{
    V<From, N> x;
    To want[N];
    for (int i = 0; i < N; i++) {
        x[i] = value<From>();
        if constexpr (is_float<From> && !is_float<To>) /* (in every type's range) */
            x[i] = (From)(next() % 1000) / 8;
        want[i] = (To)x[i];
    }
    check("converted", N, sizeof(From) * 100 + sizeof(To), converted<To, From, N>(x), want, To());
}
template <class To, int N> static void conversions()
{
    conversion<To, signed char, N>();
    conversion<To, unsigned char, N>();
    conversion<To, short, N>();
    conversion<To, unsigned short, N>();
    conversion<To, int, N>();
    conversion<To, unsigned, N>();
    conversion<To, long long, N>();
    conversion<To, unsigned long long, N>();
    conversion<To, float, N>();
    conversion<To, double, N>();
}
template <class T> static void sizes()
{
    if constexpr (sizeof(T) <= 4)
        operators<T, 4 / sizeof(T)>();
    operators<T, 8 / sizeof(T)>();
    operators<T, 16 / sizeof(T)>();
    operators<T, 32 / sizeof(T)>();
    conversions<T, 2>();
    conversions<T, 4>();
    conversions<T, 8>();
    conversions<T, 16>();
}
int main()
{
    sizes<signed char>();
    sizes<unsigned char>();
    sizes<short>();
    sizes<unsigned short>();
    sizes<int>();
    sizes<unsigned>();
    sizes<long long>();
    sizes<unsigned long long>();
    sizes<float>();
    sizes<double>();
    return failures != 0;
}
