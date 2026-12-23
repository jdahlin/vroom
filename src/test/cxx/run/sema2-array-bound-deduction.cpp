/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.deduct.type]/3: an array type includes its bound: T[] is not deduced from int[4], so T (&)[N] is the one overload (std::ranges::begin) */
template <class T> int f(T (&)[]) { return 1; }
template <class T, int N> int f(T (&)[N]) { return 10 + N; }
template <class T> int g(T (&)[5]) { return 1; }
template <class T> int g(T (&)[4]) { return 2; }
int g(...) { return 3; }
template <class T> int rows(T (&)[][3]) { return 1; }
template <class T, int N> int rows(T (&)[N][3]) { return N; }
struct Begin {
    template <class T> constexpr auto operator()(T (&t)[]) const requires(sizeof(T) >= 0) { return t + 0; }
    template <class T, unsigned long N> constexpr auto operator()(T (&t)[N]) const requires(sizeof(T) >= 0) { return t + 1; }
};
inline constexpr Begin begin{};
extern int unknown[];
int of_unknown() { return f(unknown); }
int unknown[2];
int main()
{
    int a[4] = {}, b[3] = {}, m[7][3];
    return !(f(a) == 14 && g(a) == 2 && g(b) == 3 && rows(m) == 7 && begin(a) == a + 1 && of_unknown() == 1);
}
