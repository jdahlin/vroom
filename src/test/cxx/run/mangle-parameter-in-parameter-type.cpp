// [abi:mangle.function-param]: a parameter named in a later parameter's
// type is a level further out (fL0p_, in a nested function type fL1p_) than
// one named in the return type (fp_).
extern "C" int printf(const char *, ...);

template <int N> struct B {
    int n = N;
};

template <class T> void f(T x, decltype(x) y) { printf("%d\n", (int)(x + y)); }
template <class T> void g(T x, decltype(x + 1) *y) { printf("%d\n", x + *y); }
template <class T> auto h(T x, T z) -> decltype(x + z) { return x + z; }
template <class T> void k(T x, B<sizeof(x)> a = {}, B<sizeof(x) + 1> b = {})
{
    printf("%d %d %d\n", x, a.n, b.n);
}
template <class T> void n(T x, void (*p)(decltype(x))) { p(x); }
template <class T> auto o(T x) -> void (*)(decltype(x)) { return nullptr; }

void print(int v) { printf("%d\n", v); }

int main()
{
    int two = 2;
    f(1, 2);
    g(1, &two);
    printf("%d\n", h(1, 2));
    k(1);
    n(5, print);
    printf("%d\n", o(1) == nullptr);
}
