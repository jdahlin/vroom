/* cxx-run-flags: -std=c++20 */
// [expr.sizeof]/1, [temp.res]/3: sizeof(A::x) of a dependent A is an
// expression without typename, whatever follows it.
struct S {
    int x[3];
    static char c;
};
template <class A> constexpr int f() { return sizeof(A::x) + 1; }
template <class A> constexpr int g() { return (int)sizeof(A::x) - (int)sizeof(A::c); }
template <class A, int = sizeof(A::x)> constexpr int h(int) { return 1; }
template <class A> constexpr int h(...) { return 2; }

int main()
{
    static_assert(f<S>() == 3 * sizeof(int) + 1);
    static_assert(g<S>() == 3 * sizeof(int) - 1);
    return h<S>(0) != 1 || h<int>(0) != 2;
}
