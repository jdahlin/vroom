/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [class.union]/6: which expressions change the active member of a union */
struct A { int n; };
union As { A a, b; };
constexpr void f() { As as; as.a.n = 1; as.a.~A(); as.b.~A(); }
constexpr void g() { As as; as.a.n = 1; as.b.~A(); }
union R1 { int a, b; };
struct R2 { R1 &&r; };
union R3 { R2 a, b; };
constexpr int h() { R3 r = {.a = {.r = {.a = 1}}}; r.b.r.b = 2; return r.b.r.b; }
constexpr int h2() { R3 r = {.a = {.r = {.a = 1}}}; return r.b.r.b; }
constexpr int h3() { R3 r = {.a = {.r = {.a = 1}}}; return r.a.r.b; }
struct X1 { char *p; constexpr ~X1() { } };
struct Y : X1 { int y; virtual constexpr ~Y() { } };
struct Z : Y { int z; constexpr ~Z() override { } };
constexpr int k() { char b[3]{}; Z z; z.p = b; z.z = 4; ((Y&)z).Y::~Y(); z.z = 3; int r = z.z; return r; }
constexpr int i = h();
constexpr int i3 = h3();
struct Q { int n; };
union Q2 { int n; Q q; };
constexpr int m1() { Q2 u = {.n = 1}; u.q = Q{2}; return u.q.n; }
constexpr int m2() { Q2 u = {.n = 1}; u.q.operator=(Q{2}); return u.q.n; }
static_assert(m1() == 2);
static_assert(m2() == 2);
template <class T> constexpr int m3() { Q2 u = {.n = 1}; u.q.operator=(T{2}); return u.q.n; }
static_assert(m3<Q>() == 2);
struct N { int n = 1; int x; constexpr int f() { return 1; } };
union N2 { int n; N q; };
constexpr int m4() { N2 u = {.n = 1}; u.q.x = 2; return 1; }
static_assert(m4());
constexpr int m5() { N2 u = {.n = 1}; return u.q.f(); }
static_assert(m5());
struct Tag1 {}; struct Tag2 {}; struct Tag3 {};
union V {
    int a, b;
    constexpr V(Tag1) : a(a = 1) {}
    constexpr V(Tag2) : a(b = 1) {}
    constexpr V(Tag3) : a() { b = 1; }
};
constinit V v1 = Tag1();
constinit V v2 = Tag2();
constinit V v3 = Tag3();
