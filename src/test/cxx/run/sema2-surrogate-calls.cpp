/* cxx-run-flags: -std=c++20 -fsema2 */
/* [over.call.object]/2-/3: several surrogate call functions, and beside
   operator()s; using-declarators expanded ([namespace.udecl]) */
extern "C" int printf(const char *, ...);
using I = int (*)(int);
using D = int (*)(double, ...);
using R = int (&)(const char *);
int fi(int i) { return i; }
int fd(double, ...) { return 20; }
int fr(const char *) { return 30; }
struct Several {
    operator I() const { return fi; }
    operator D() const { return fd; }
    operator R() { return fr; }
};
struct Beside : Several {
    int operator()(int, int) const { return 40; }
    template <class T> int operator()(T *) const { return 50; }
};
template <class... Fs> struct Overloads : Fs... { using Fs::operator()...; };
template <class... Fs> Overloads(Fs...) -> Overloads<Fs...>;
struct A { int f(int) { return 1; } using type = int; A(int) {} A() = default; };
struct B { int f(char) { return 2; } B(const char *) {} B() = default; };
template <class... Ts> struct Uses : Ts... { using Ts::f..., Ts::Ts...; int g() { return 7; } };
int main()
{
    Several s;
    printf("%d %d %d %d\n", s(1), s(1.5), s(1, 2), s("s"));
    Beside b;
    int n = 0;
    printf("%d %d %d %d\n", b(3), b(1, 2), b(&n), b(2.5));
    Overloads o{[](int) { return 1; }, [](const char *) { return 2; }, [&](double) { return n + 3; }};
    printf("%d %d %d\n", o(1), o("s"), o(1.5));
    Uses<A, B> u;
    printf("%d %d %d\n", u.f(1), u.f('c'), u.g());
}
