/* cxx-run-flags: -std=c++20 */
// [dcl.spec.auto]/10: each overload with a deduced return type is deduced from
// its own definition, in whatever order they are defined after the class.
struct A {
    inline auto f(int);
    inline auto f(int, int);
    inline auto f(int, int, int);
};
inline auto A::f(int a) { return (char)a; }
inline auto A::f(int a, int b) { return f(a) + (long)b; }
inline auto A::f(int a, int b, int c) { return f(a, b) + 0.5 + c; }

int main()
{
    A a;
    static_assert(sizeof(a.f(1)) == 1);
    static_assert(__is_same(decltype(a.f(1, 2)), long));
    return a.f(1, 2, 3) != 6.5;
}
