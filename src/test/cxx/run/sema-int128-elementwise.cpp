/* [ext:clang_elementwise]: the saturating sum and difference, the least and the
   greatest of __int128 values, as constants and at run time */
/* cxx-run-flags: -std=c++20 */
using S = __int128;
using U = unsigned __int128;
constexpr U all = ~U(0);
constexpr S greatest = S(all >> 1), least = -greatest - 1;
template <class T> [[gnu::noinline]] constexpr T add(T a, T b)
{
    return __builtin_elementwise_add_sat(a, b);
}
template <class T> [[gnu::noinline]] constexpr T sub(T a, T b)
{
    return __builtin_elementwise_sub_sat(a, b);
}
constexpr bool test()
{
    return add<S>(greatest, 1) == greatest && add<S>(least, -1) == least &&
           add<S>(greatest, -1) == greatest - 1 && add<U>(all, 1) == all &&
           add<U>(all - 5, 3) == all - 2 && sub<S>(least, 1) == least &&
           sub<S>(greatest, -1) == greatest && sub<S>(5, 7) == -2 &&
           sub<U>(1, 2) == 0 && sub<U>(all, 1) == all - 1 &&
           __builtin_elementwise_max(S(-3), S(2)) == 2 &&
           __builtin_elementwise_min(S(-3), S(2)) == -3 &&
           __builtin_elementwise_max(all, U(2)) == all;
}
static_assert(test());

/* every pair of values at the ends of the words, against the sum and the
   difference in the words' own arithmetic */
template <class T> static bool pairs(T lowest, T highest)
{
    static T values[] = {0,  1,  2,  T(-1), T(-2), T(~0ull), T(~0ull) + 1, lowest,
                         lowest + 1, highest, highest - 1, highest - T(~0ull)};
    for (T a : values)
        for (T b : values) {
            T sum, difference;
            bool over = __builtin_add_overflow(a, b, &sum);
            bool under = __builtin_sub_overflow(a, b, &difference);
            if (over)
                sum = b < 0 ? lowest : highest;
            if (under)
                difference = b < 0 ? highest : lowest;
            if (add<T>(a, b) != sum || sub<T>(a, b) != difference)
                return false;
            if (__builtin_elementwise_max(a, b) != (a < b ? b : a) ||
                __builtin_elementwise_min(a, b) != (a < b ? a : b))
                return false;
        }
    return true;
}
template <class T> using Two = T __attribute__((ext_vector_type(2)));
int main()
{
    if (!test())
        return 1;
    if (!pairs<S>(least, greatest))
        return 2;
    if (!pairs<U>(0, all))
        return 3;
    volatile int one = 1;
    Two<S> a = {greatest, S(-one)}, b = {S(one), S(-one)};
    Two<S> c = __builtin_elementwise_add_sat(a, b);
    if (c[0] != greatest || c[1] != -2)
        return 4;
    return 0;
}
