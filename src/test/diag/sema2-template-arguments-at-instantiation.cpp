/* diag-vxx-flags: -std=c++20 -fsyntax-only -fsema2 */
/* [temp.deduct]/2, [temp.res]/8: a dependent value for a type parameter fails the instantiation's
   deduction, not the definition */
template <typename... Ts> constexpr bool True() { return true; }
template <typename T> struct B {
    template <typename... Ts> B(T val, Ts... tail) requires(True<tail...>()) {}
};
B b(42, 43);
template <typename T> auto f(T t) { return True<t>(); }
int a = f(1);
template <typename T> void never(T t) { True<t>(); }
/* packs of a class template and of its member template, of different lengths or another type */
template <class A, class C> struct P { A a; C b; };
template <typename... T> struct Z {
    template <typename... U> int f(P<T, U>...);
};
int c = Z<int, long>().f(P<long, char>{1, 2}, P<long, short>{3, 4});
int d = Z<int, long>().f(P<int, char>{1, 2});
/* a function's name with template arguments before :: */
int g();
g<int>::Y e;
