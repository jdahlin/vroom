/* cxx-run-flags: -std=c++20 */
// [dcl.spec.auto]/10: each overload with a deduced return type is deduced from
// its own definition, in whatever order they are defined after the class.
template <class T> struct A {
    auto f(int);
    auto f(int, int);
    auto f(T, int, int);
};
template <class T> auto A<T>::f(T a, int b, int c) { return f(a, b) + 0.5 + c; }
template <class T> auto A<T>::f(int a, int b) { return f(a) + (short)b; }
template <class T> auto A<T>::f(int a) { return (char)a; }

int main()
{
    A<int> a;
    static_assert(sizeof(a.f(1)) == 1);
    static_assert(__is_same(decltype(a.f(1, 2)), int));
    return a.f(1, 2, 3) != 6.5;
}
