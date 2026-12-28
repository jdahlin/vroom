//% skip when=os:emscripten why=WebAssembly has no _Float16 or __bf16 (clang refuses them)
/* sema2, [abi:calls]: objects whose place is the target's to say, passed
 * between two functions neither of which sees the other: every register the
 * others leave is taken by a number behind them, so a place read wrong shows.
 * -DCALLER and -DCALLEE build the halves, for one half by another compiler.
 */
/* cxx-run-flags: -std=c++20 */
#if !defined CALLER && !defined CALLEE
#define CALLER
#define CALLEE
#endif

struct Root {
    long double x;
};
struct Empty {
};
struct Derived : Root {
};
struct WithEmpty : Empty {
    long double x;
};
struct InArray {
    long double x[1];
};
union Doubles {
    long double x, y;
};
union Mixed {
    long double x;
    int i;
};
struct Two {
    long double x, y;
};
struct alignas(32) Aligned {
    long double x;
};
/* AAPCS64 places it by its members' alignment, not its own */
struct alignas(16) Pair {
    long a, b;
};
struct PairInside {
    alignas(16) long a;
    long b;
};
struct DerivedPair : Pair {
};
struct alignas(16) Lone {
    long a;
};
struct Whole {
    __int128 a;
};
struct [[gnu::packed]] PackedWhole {
    __int128 a;
};
struct alignas(16) Floats {
    float a, b, c, d;
};
typedef int Ints __attribute__((vector_size(16)));
typedef float Lanes __attribute__((vector_size(16)));
typedef int Short __attribute__((vector_size(8)));
struct Vectors {
    Ints a;
    Lanes b;
};
struct alignas(32) AlignedVectors {
    Ints a, b;
};
struct VectorAndNumber {
    Ints a;
    long double b;
};
struct alignas(16) ShortVectors {
    Short a, b;
};
struct Half {
    _Float16 h[1];
};
struct Halves {
    _Float16 a, b, c;
};
struct FourHalves {
    _Float16 a, b, c, d;
};
#define EACH(X)                                                                \
    X(Derived)                                                                 \
    X(WithEmpty)                                                               \
    X(InArray)                                                                 \
    X(Doubles)                                                                 \
    X(Mixed)                                                                   \
    X(Two)                                                                     \
    X(Aligned)                                                                 \
    X(Pair)                                                                    \
    X(PairInside)                                                              \
    X(DerivedPair)                                                             \
    X(Lone)                                                                    \
    X(Whole)                                                                   \
    X(PackedWhole)                                                             \
    X(Floats)                                                                  \
    X(Vectors)                                                                 \
    X(AlignedVectors) \
    X(VectorAndNumber)                                                         \
    X(ShortVectors)                                                            \
    X(Half)                                                                    \
    X(Halves) \
    X(FourHalves)

/* what is not padding, by the bytes each has: from 133 up, so that those of a
   long double are a number */
template <typename T> inline constexpr int data_bytes = sizeof(T);
template <> inline constexpr int data_bytes<Derived> = __LDBL_MANT_DIG__ == 64 ? 10 : sizeof(long double);
template <> inline constexpr int data_bytes<WithEmpty> = data_bytes<Derived>;
template <> inline constexpr int data_bytes<InArray> = data_bytes<Derived>;
template <> inline constexpr int data_bytes<Doubles> = data_bytes<Derived>;
template <> inline constexpr int data_bytes<Mixed> = data_bytes<Derived>;
template <> inline constexpr int data_bytes<Two> = data_bytes<Derived>;
template <> inline constexpr int data_bytes<Aligned> = data_bytes<Derived>;
template <> inline constexpr int data_bytes<Lone> = sizeof(long);

#define DECLARE(T)                                                             \
    int early_##T(int, T, long, double);                                       \
    int late_##T(long, long, long, long, long, double, double, double, double, \
                 double, double, T, long, T, double);                          \
    T back_##T(int, const T *);
EACH(DECLARE)

#ifdef CALLEE
template <typename T> static bool filled(const T &t, int with)
{
    auto *bytes = reinterpret_cast<const unsigned char *>(&t);
    for (int i = 0; i < data_bytes<T>; i++)
        if (bytes[i] != static_cast<unsigned char>(with + i % 3))
            return false;
    return true;
}
#define DEFINE(T)                                                              \
    int early_##T(int a, T t, long b, double c)                                \
    {                                                                          \
        return a == 1 && filled(t, 133) && b == 2 && c == 3;                     \
    }                                                                          \
    int late_##T(long a, long b, long c, long d, long e, double f, double g,   \
                 double h, double i, double j, double k, T t, long l, T u,     \
                 double m)                                                     \
    {                                                                          \
        return a == 1 && b == 2 && c == 3 && d == 4 && e == 5 && f == 6 &&     \
               g == 7 && h == 8 && i == 9 && j == 10 && k == 11 &&             \
               filled(t, 135) && l == 12 && filled(u, 137) && m == 13;             \
    }                                                                          \
    T back_##T(int a, const T *t)                                              \
    {                                                                          \
        if (a != 4)                                                            \
            return {};                                                         \
        return *t;                                                             \
    }
EACH(DEFINE)
#endif

#ifdef CALLER
template <typename T> static T made(int with)
{
    T t = {};
    auto *bytes = reinterpret_cast<unsigned char *>(&t);
    for (int i = 0; i < data_bytes<T>; i++)
        bytes[i] = static_cast<unsigned char>(with + i % 3);
    return t;
}
template <typename T> static bool same(const T &x, const T &y)
{
    return !__builtin_memcmp(&x, &y, data_bytes<T>);
}

int main()
{
    int number = 0;
#define CHECK(T)                                                               \
    {                                                                          \
        number++;                                                              \
        T five = made<T>(133), seven = made<T>(135), nine = made<T>(137);            \
        if (!early_##T(1, five, 2, 3))                                         \
            return number;                                                     \
        if (!late_##T(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, seven, 12, nine, 13)) \
            return number + 50;                                                \
        T returned = back_##T(4, &nine);                                       \
        if (!same(returned, nine))                                             \
            return number + 100;                                               \
    }
    EACH(CHECK)
    return 0;
}
#endif
