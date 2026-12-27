// [class.copy.ctor]: members defaulted after their declaration, in class
// templates and with virtual bases; non-trivial parameters of functions,
// function pointers and overridden virtual functions
extern "C" int printf(const char *, ...);
struct S {
    int n;
    S() : n(77) { printf("S()\n"); }
    S(int n) : n(n) { printf("S(%d)\n", n); }
    S(const S &o) : n(o.n) { printf("copy %d\n", n); }
    S(S &&o) : n(o.n) { o.n = -1; printf("move %d\n", n); }
    S &operator=(const S &o) { n = o.n; printf("copy= %d\n", n); return *this; }
    S &operator=(S &&o) { n = o.n; o.n = -2; printf("move= %d\n", n); return *this; }
    ~S() { printf("~S %d\n", n); }
};
struct D { D(); D(const D &); D(D &&); D &operator=(const D &) = default; D &operator=(D &&) = default; ~D(); S s; int k = 4; };
D::D() = default;
D::D(const D &) = default;
D::D(D &&) = default;
D::~D() = default;
template <class T> struct Tm { T t; Tm() = default; Tm(const Tm &) = default; Tm &operator=(const Tm &) = default; T get() { T l = t; return l; } T dir() { return t; } };
template <class T> T pass(T v) { return v; }
template <class T> struct Array {
    static Array make() { Array a; a.value = 3; return a; }
    Array() = default;
    Array(const Array &) = delete;
    template <class U> Array(Array<U> &&other) : value(other.value + 1) {}
    int value = 0;
};
struct VB { S s; VB() : s(1) {} };
struct L : virtual VB { int l = 2; };
struct R : virtual VB { int r = 3; };
struct J : L, R { S j; J() : j(4) {} };
D mk() { return D(); }
int count(S a, S b) { return a.n + b.n; }
S one(S x) { return x; }
struct Fun { S m; S call(S x) const { return x; } virtual S v(S x) { return m; } };
struct Fun2 : Fun { S v(S x) override { return x; } };
int main()
{
    D d; D e = d; d = e; d = mk(); D f = mk();
    Tm<S> t; Tm<S> u = t; u = t; u.get(); u.dir(); pass(u); pass(S(9));
    printf("%d\n", Array<int>::make().value);
    J j; J k = j; printf("%d %d %d\n", k.l, k.r, k.s.n); k = j;
    printf("%d\n", count(S(1), S(2)));
    Fun2 g; Fun &h = g; S q = h.v(S(5)); g.call(q); h.Fun::v(q);
    S (*p)(S) = one; p(q);
}
