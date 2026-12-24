/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only -fms-compatibility */
template <class T> struct Base { T i; };
template <class T> struct Derived : Base<T> {
    int i;
    int f() { return i + Base::i; }
};
int g(Derived<int> d) { return d.f(); }
struct None { int f() { return Base::i; } };
