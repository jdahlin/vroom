// Every operator on vectors of every lane type at 8, 16, 32 and 64 bytes, each
// lane against the scalar operator's answer.  The program's status is 0 when
// all agree; a wrong lane prints the operator and the lane type.
extern "C" int printf(const char *, ...);

template <class T, int N> using Vec __attribute__((ext_vector_type(N))) = T;

template <class T> struct MaskOf;
template <> struct MaskOf<signed char> { using type = signed char; };
template <> struct MaskOf<unsigned char> { using type = signed char; };
template <> struct MaskOf<short> { using type = short; };
template <> struct MaskOf<unsigned short> { using type = short; };
template <> struct MaskOf<int> { using type = int; };
template <> struct MaskOf<unsigned> { using type = int; };
template <> struct MaskOf<long> { using type = long; };
template <> struct MaskOf<unsigned long> { using type = long; };
template <> struct MaskOf<float> { using type = int; };
template <> struct MaskOf<double> { using type = long; };

template <class T> constexpr bool is_float = false;
template <> constexpr bool is_float<float> = true;
template <> constexpr bool is_float<double> = true;

int failures = 0;

// the edges of each type and some values between
template <class T> T sample(int i)
{
    if constexpr (is_float<T>) {
        static const T values[] = {0,    -0.0f, 1,     -1,    0.5f, -2.75f,
                                   1e9f, -1e9f, 255.9f, 65535, 3,    1e-30f,
                                   __builtin_nanf(""), __builtin_inff()};
        return values[i % 14];
    } else {
        static const unsigned long values[] = {
            0, 1, ~0ul, 0x7f, 0x80, 0xff, 0x7fff, 0x8000, 0xffff, 0x7fffffff,
            0x80000000, 0xffffffff, 0x7fffffffffffffff, 0x8000000000000000,
            0x0123456789abcdef, 0xfedcba9876543210, 42, 1000003};
        return static_cast<T>(values[i % 18]);
    }
}

template <class T> bool same(T a, T b)
{
    return __builtin_memcmp(&a, &b, sizeof a) == 0 || (a != a && b != b);
}

template <class R, int N, class V, class E>
__attribute__((noinline)) void check(const char *what, V got, const E &expected)
{
    for (int i = 0; i < N; i++)
        if (!same<R>(got[i], expected[i])) {
            printf("%s: %s lane %d\n", __PRETTY_FUNCTION__, what, i);
            failures++;
            return;
        }
}

#define BINARY(OP)                                                             \
    {                                                                          \
        T e[N], f[N], g[N];                                                    \
        for (int i = 0; i < N; i++) {                                          \
            e[i] = static_cast<T>(x[i] OP y[i]);                               \
            f[i] = static_cast<T>(x[i] OP s);                                  \
            g[i] = static_cast<T>(s OP y[i]);                                  \
        }                                                                      \
        check<T, N>("x " #OP " y", a OP b, e);                                 \
        check<T, N>("x " #OP " s", a OP s, f);                                 \
        check<T, N>("s " #OP " y", s OP b, g);                                 \
        Vec<T, N> c = a;                                                       \
        c OP##= b;                                                            \
        check<T, N>("x " #OP "= y", c, e);                                     \
    }

#define COMPARE(OP)                                                            \
    {                                                                          \
        M e[N], f[N];                                                          \
        for (int i = 0; i < N; i++) {                                          \
            e[i] = static_cast<M>(-static_cast<M>(x[i] OP y[i]));              \
            f[i] = static_cast<M>(-static_cast<M>(x[i] OP s));                 \
        }                                                                      \
        check<M, N>("x " #OP " y", a OP b, e);                                 \
        check<M, N>("x " #OP " s", a OP s, f);                                 \
    }

#define SHIFT_BY(K)                                                            \
    if constexpr (K < 8 * sizeof(T)) {                                         \
        T e[N], f[N];                                                          \
        for (int i = 0; i < N; i++) {                                          \
            e[i] = static_cast<T>(static_cast<unsigned long>(x[i]) << K);      \
            f[i] = static_cast<T>(x[i] >> K);                                  \
        }                                                                      \
        check<T, N>("x << " #K, a << K, e);                                    \
        check<T, N>("x >> " #K, a >> K, f);                                    \
    }

#define DIVIDE_BY(D)                                                           \
    {                                                                          \
        T e[N], f[N];                                                          \
        for (int i = 0; i < N; i++) {                                          \
            e[i] = static_cast<T>(x[i] / static_cast<T>(D));                   \
            f[i] = static_cast<T>(x[i] % static_cast<T>(D));                   \
        }                                                                      \
        check<T, N>("x / " #D, a / static_cast<T>(D), e);                      \
        check<T, N>("x % " #D, a % static_cast<T>(D), f);                      \
    }

template <class T, int N> __attribute__((noinline)) void operators(int seed)
{
    using M = typename MaskOf<T>::type;
    T x[N], y[N];
    Vec<T, N> a, b;
    for (int i = 0; i < N; i++) {
        a[i] = x[i] = sample<T>(i + seed);
        b[i] = y[i] = sample<T>(i * 5 + seed * 3 + 1);
        if (i % 4 == 3)
            b[i] = y[i] = x[i];
    }
    T s = sample<T>(seed + 2);
    BINARY(+)
    BINARY(-)
    BINARY(*)
    {
        // a scalar in memory, which the broadcast may read there
        T kept[2] = {sample<T>(seed + 5), s}, e[N];
        const T *p = kept + 1;
        __asm__("" : "+r"(p) : : "memory");
        for (int i = 0; i < N; i++)
            e[i] = static_cast<T>(x[i] + kept[1]);
        check<T, N>("x + *p", a + *p, e);
    }
    COMPARE(==)
    COMPARE(!=)
    COMPARE(<)
    COMPARE(<=)
    COMPARE(>)
    COMPARE(>=)
    {
        T e[N], f[N];
        M g[N];
        for (int i = 0; i < N; i++) {
            e[i] = static_cast<T>(-x[i]);
            f[i] = s;
            g[i] = static_cast<M>(-static_cast<M>(!x[i]));
        }
        check<T, N>("-x", -a, e);
        check<T, N>("splat", Vec<T, N>(s), f);
        check<M, N>("!x", !a, g);
    }
    if constexpr (is_float<T>) {
        BINARY(/)
    } else {
        BINARY(&)
        BINARY(|)
        BINARY(^)
        T e[N], least[N], most[N], left[N], right[N];
        Vec<T, N> by;
        for (int i = 0; i < N; i++) {
            int k = (i * 3 + seed) % static_cast<int>(8 * sizeof(T));
            by[i] = static_cast<T>(k);
            e[i] = static_cast<T>(~x[i]);
            least[i] = x[i] < y[i] ? x[i] : y[i];
            most[i] = x[i] > y[i] ? x[i] : y[i];
            left[i] = static_cast<T>(static_cast<unsigned long>(x[i]) << k);
            right[i] = static_cast<T>(x[i] >> k);
        }
        check<T, N>("~x", ~a, e);
        check<T, N>("min", __builtin_elementwise_min(a, b), least);
        check<T, N>("max", __builtin_elementwise_max(a, b), most);
        check<T, N>("x << y", a << by, left);
        check<T, N>("x >> y", a >> by, right);
        SHIFT_BY(0)
        SHIFT_BY(1)
        SHIFT_BY(7)
        SHIFT_BY(8)
        SHIFT_BY(31)
        SHIFT_BY(63)
        DIVIDE_BY(1)
        DIVIDE_BY(2)
        DIVIDE_BY(3)
        DIVIDE_BY(7)
        DIVIDE_BY(64)
        DIVIDE_BY(100)
        if constexpr (sizeof(T) > 1) {
            DIVIDE_BY(255)
            DIVIDE_BY(256)
            DIVIDE_BY(32767)
        }
        if constexpr (static_cast<T>(-1) > 0) {
            DIVIDE_BY(-1)
            DIVIDE_BY(-2)
        }
        T one = static_cast<T>(seed % 8);
        for (int i = 0; i < N; i++)
            left[i] = static_cast<T>(static_cast<unsigned long>(x[i]) << one);
        check<T, N>("x << s", a << one, left);
    }
}

// only values the destination can hold: the others are undefined
template <class To, class From, int N>
__attribute__((noinline)) void conversion(int seed)
{
    Vec<From, N> a;
    To e[N];
    for (int i = 0; i < N; i++) {
        From v = sample<From>(i + seed);
        if constexpr (is_float<From> && !is_float<To>)
            v = static_cast<From>((i * 37 + seed * 11) % 128) + From(0.75);
        a[i] = v;
        e[i] = static_cast<To>(v);
    }
    check<To, N>("convert", __builtin_convertvector(a, Vec<To, N>), e);
}

template <class To, int N> void conversions_to(int seed)
{
    conversion<To, signed char, N>(seed);
    conversion<To, unsigned char, N>(seed);
    conversion<To, short, N>(seed);
    conversion<To, unsigned short, N>(seed);
    conversion<To, int, N>(seed);
    conversion<To, unsigned, N>(seed);
    conversion<To, long, N>(seed);
    conversion<To, unsigned long, N>(seed);
    conversion<To, float, N>(seed);
    conversion<To, double, N>(seed);
}

template <int N> void conversions(int seed)
{
    conversions_to<signed char, N>(seed);
    conversions_to<unsigned char, N>(seed);
    conversions_to<short, N>(seed);
    conversions_to<unsigned short, N>(seed);
    conversions_to<int, N>(seed);
    conversions_to<unsigned, N>(seed);
    conversions_to<long, N>(seed);
    conversions_to<unsigned long, N>(seed);
    conversions_to<float, N>(seed);
    conversions_to<double, N>(seed);
}

template <int Bytes> void widths(int seed)
{
    operators<signed char, Bytes>(seed);
    operators<unsigned char, Bytes>(seed);
    operators<short, Bytes / 2>(seed);
    operators<unsigned short, Bytes / 2>(seed);
    operators<int, Bytes / 4>(seed);
    operators<unsigned, Bytes / 4>(seed);
    operators<long, Bytes / 8>(seed);
    operators<unsigned long, Bytes / 8>(seed);
    operators<float, Bytes / 4>(seed);
    operators<double, Bytes / 8>(seed);
}

int main()
{
    for (int seed = 0; seed < 18; seed++) {
        widths<8>(seed);
        widths<16>(seed);
        widths<32>(seed);
        widths<64>(seed);
        conversions<2>(seed);
        conversions<4>(seed);
        conversions<8>(seed);
        conversions<16>(seed);
    }
    return failures != 0;
}
