/* cxx-run-vflags: -fvir-cxx=only */
// the direct VIR builder's built-in <=> ([expr.spaceship])
// std: c++20
namespace std
{
struct strong_ordering {
    signed char v;
    static const strong_ordering less, equal, equivalent, greater;
};
inline constexpr strong_ordering strong_ordering::less{-1},
    strong_ordering::equal{0}, strong_ordering::equivalent{0},
    strong_ordering::greater{1};
struct partial_ordering {
    signed char v;
    static const partial_ordering less, equivalent, greater, unordered;
};
inline constexpr partial_ordering partial_ordering::less{-1},
    partial_ordering::equivalent{0}, partial_ordering::greater{1},
    partial_ordering::unordered{-127};
} // namespace std
extern "C" int printf(const char *, ...);

enum class E : unsigned char { a, b };

template <class T> __attribute__((noinline)) void order(T x, T y)
{
    auto o = x <=> y;
    printf("%d %d %d\n", o.v, (y <=> x).v, (x <=> x).v);
}

int main()
{
    volatile int one = 1;
    order<int>(-one, one);
    order<unsigned>(-one, one);
    order<signed char>(-one, one);
    order<unsigned long long>(5, one);
    order<double>(one, 2.5);
    volatile float zero = 0;
    order<float>(zero / zero, one);
    order<E>(E::a, E::b);
    int array[2] = {};
    order<int *>(array, array + 1);
    order<__int128>(-one, one);
    order<unsigned __int128>(-one, one);
    order<long double>(one, 2.5L);
}
