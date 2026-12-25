/* cxx-run-flags: -std=c++20 -fsema2 */
// [dcl.fct.def.default]/5: a defaulted comparison is defined when it is used, so what it calls is not instantiated
// before (WebKit's RectCorners of a class without operator==)
extern "C" int printf(const char *, ...);
template <class T, int N> struct Array { T v[N]; };
template <class T> constexpr bool same(const T &a, const T &b) { return a == b; }
template <class T, int N> constexpr bool operator==(const Array<T, N> &a, const Array<T, N> &b)
{ for (int i = 0; i < N; i++) if (!same(a.v[i], b.v[i])) return false; return true; }
struct Input { double x; };
template <class T> struct Corners { Array<T, 2> c; bool operator==(const Corners &) const = default; };
struct Pair { Corners<int> a, b; bool operator==(const Pair &) const = default; };
int main() {
    Corners<Input> unused{}; constexpr Corners<int> one{{1, 2}}; static_assert(one == one);
    Pair p{{{1, 2}}, {{3, 4}}}, q{{{1, 2}}, {{3, 5}}};
    printf("%d %d %d\n", (int)unused.c.v[0].x, p == p, p == q);
}
