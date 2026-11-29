extern "C" int printf(const char *, ...);
struct B { int v; B() = default; B(int x) : v(x) {} };
struct D : B { using B::B; D(long x) : B((int)x + 1) {} int w = 4; };
struct P { int p = 1; P() = default; P(int, int) {} };
struct Q { int q = 0; Q() {} Q(int x) : q(x) {} };
struct R { int r = 0; R() {} R(int x) : r(-x) {} };
struct Two : Q, R { using Q::Q; using R::R; Two() : Q(1), R(2) {} };
struct H { int a; H(int x, int y = int(7)) : a(x * 10 + y) {} };
template<class T> struct TS { int s; TS(int n, const T &t = T()) : s(n + t.p) {} };
template<class T> struct TD : TS<T> { using TS<T>::TS; };
int main() {
    D d; D e{}; D f(2L); Two t; TD<P> td(5); TD<P> te(5, P());
    printf("%d %d %d %d %d %d %d %d\n", e.v, e.w, d.w, f.v, t.q, t.r, td.s, te.s);
}
