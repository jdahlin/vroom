// [class.copy.ctor], [class.copy.assign]: implicit copy and move members
// member by member, bases, a virtual table pointer kept; objects passed,
// returned and elided ([class.copy.elision]) in the order clang has
extern "C" int printf(const char *, ...);
struct S {
    int n;
    S(int n) : n(n) { printf("S(%d)\n", n); }
    S(const S &o) : n(o.n) { printf("copy %d\n", n); }
    S(S &&o) : n(o.n) { o.n = -1; printf("move %d\n", n); }
    S &operator=(const S &o) { n = o.n; printf("copy= %d\n", n); return *this; }
    S &operator=(S &&o) { n = o.n; o.n = -2; printf("move= %d\n", n); return *this; }
    ~S() { printf("~S %d\n", n); }
};
struct Base { S b; int tail; Base(int n) : b(n), tail(n * 2) {} };
struct H : Base { S m; const char *p; char c; H(int a, int b) : Base(a), m(b), p("x"), c('c') {} };
struct V { S s; virtual int f() { return s.n; } V(int n) : s(n) {} };
struct VD : V { int extra; VD(int n) : V(n), extra(n + 1) {} int f() override { return extra; } };
struct W { H h; W() : h(20, 21) {} };
void take(S s) { printf("take %d\n", s.n); }
S make(int n) { return S(n); }
H makeh(int n) { return H(n, n + 1); }
S local(int n) { S s(n); return s; }
S pick(bool b) { S x(1), y(2); if (b) return x; return y; }
S inner(int k) { S x(30); while (k--) { S y(31); if (k == 1) return y; } return x; }
S param(S s) { return s; }
H both(H h) { H g = h; return g; }
int main()
{
    H h(1, 2);
    H k = h;
    printf("%d %d %d %s %c\n", k.b.n, k.tail, k.m.n, k.p, k.c);
    H m = W().h;
    k = m;
    k = W().h;
    k = makeh(4);
    printf("%d %d\n", k.b.n, k.tail);
    take(S(5));
    S a = make(6);
    take(a);
    take(make(7));
    S b = local(8);
    S c = pick(true);
    S e = inner(3);
    S f = inner(1);
    S d = param(S(9));
    both(k);
    d = make(10);
    VD v(3);
    VD w = v;
    V sliced = w;
    printf("%d %d\n", w.f(), sliced.f());
    w = v;
    sliced = w;
    printf("%d %d\n", w.f(), sliced.f());
}
