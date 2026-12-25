/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.point]/8: a constructor used before a class it converts to its base is complete is instantiated at the
// end of the translation unit, where the class is known to derive (WTF's Ref)
extern "C" int printf(const char *, ...);
template <class T> struct Ref {
    T *m;
    explicit Ref(T &t) : m(&t) {}
    template <class X> Ref(Ref<X> &&o) : m(&o.leak()) {}
    T &leak() { return *m; }
};
struct Base { int b = 1; }; struct Derived;
int take(Ref<Base> &&r) { return r.m->b; }
struct User { int f(Ref<Derived> &&s) { return take(static_cast<Ref<Derived> &&>(s)); } };
struct First { int a = 5; };
struct Derived : First, Base { Derived() { b = 7; } };
int main() { Derived d; User u; printf("%d\n", u.f(Ref<Derived>(d))); }
