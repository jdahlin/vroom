/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
template <class T, class> struct S {
    using A = T;
    template <class> struct I { I(typename A::F) {} };
};
S<int, int>::I i;
struct Noisy { int x; consteval Noisy(int x) : x(x) {} ~Noisy() {} };
struct Function { template <typename F> Function(F) {} };
struct Options { int x; Function function{[noisy = Noisy{x}] {}}; };
int foo();
Options options{foo()};
