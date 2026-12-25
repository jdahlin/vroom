/* cxx-run-flags: -fsema2 -w */
extern "C" int printf(const char *, ...);
/* [dcl.init.list]/3.9: a reference to a function from a list of its name */
double twice(double x) { return 2 * x; }
float twice(float x) { return 3 * x; }
template <class T> T same(T t) { return t; }
using Double = double(double);
Double &one{twice};
Double &two = {twice};
Double &&three{twice};
Double &four{same};
double take(Double &f) { return f(4); }
/* CWG1584: no T makes `T const` a function type */
template <class T> constexpr int kind = 0;
template <class T> constexpr int kind<const T> = 1;
template <class T> constexpr int pointed = 0;
template <class T> constexpr int pointed<const T *> = 1;
static_assert(kind<void()> == 0 && kind<const int> == 1);
static_assert(pointed<void (*)()> == 0 && pointed<const int *> == 1);
template <class T> int refers(const T &f) { return sizeof(&f); }
/* [class.temporary]/6: what a default member initializer binds ends with
   the aggregate that is a temporary */
struct Resets { int &x; constexpr ~Resets() { x = 0; } };
struct Binds { int &x; const Resets &r = Resets{x}; };
constexpr int after() { int x = 1; Binds{x}; return x; }
constexpr int during() { int x = 1; int y = (Binds{x}, x); return y * 10 + x; }
constexpr int extended() { int x = 1; int y = 0; { Binds b{x}; y = x; } return y * 10 + x; }
static_assert(after() == 0 && during() == 10 && extended() == 10);
/* a constant of a template's body in the constraints of a lambda called
   outside it */
consteval auto nested(auto first)
{
    constexpr bool a = true;
    return [](auto) requires a {
        constexpr bool b = sizeof(int) == 4;
        return [](auto x) requires a && b { return x + 1; };
    }(first);
}
static_assert(nested(1)(2) == 3);
/* [over.match.class.deduct]/1: the guide of a constructor names what the
   constructor may */
struct Holder { protected: struct type { int n = 5; }; };
template <class T> struct Derived : Holder {
    int n;
    Derived(T, typename T::type t) : n(t.n) {}
};
/* decltype of a statement expression waits for the arguments of a generic
   lambda, in an instantiation too */
template <int N> struct Number { static constexpr int value = N; };
struct Pair { int a, b; };
template <class T> int bindings(T t)
{
    auto two = [](auto u) -> decltype(({ auto [x, y] = u; Number<2>(); })) { return {}; };
    return decltype(two(t))::value;
}
/* [temp.param]/17: a pack of placeholders of the enclosing pack's templates */
template <class> struct Box { int n; constexpr Box(int i) : n(i) {} };
Box(int) -> Box<int>;
template <template <class> class... T> struct Boxes {
    template <T... V> static consteval int sum() { return (V.n + ... + 0); }
};
static_assert(Boxes<Box, Box>::sum<3, 4>() == 7);
int main()
{
    printf("%g %g %g %g %g\n", one(1), two(2), three(3), four(4), take({twice}));
    printf("%d\n", refers(take) == sizeof(void *));
    Derived d = {Holder(), {}};
    printf("%d %d\n", d.n, bindings(Pair{1, 2}));
}
