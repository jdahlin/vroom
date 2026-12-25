/* [dcl.init.aggr]/5: an element of an aggregate without an initializer is
   initialized from {}: by its default constructor, also when that is a
   constructor template's specialization.  [class.default.ctor]/1: a function
   parameter pack needs no argument. */
void *operator new(__SIZE_TYPE__, void *at) noexcept
{
    return at;
}
extern "C" void *memset(void *, int, __SIZE_TYPE__);
struct T { int a = 1; template <class U = int> T() {} };
struct M { T t; int q; };
struct D { int n; T t; };
struct BT : T { int q; };
struct Holds { M m; Holds() : m{} {} };
struct N { M m; int k; };
M s{};
T sy[2] = {};
struct V { int a; template <class... A> V(A...) : a(7) {} };
struct K { V v; K() {} };
struct KI { V v; };
struct MV { V v; int q; };
namespace constant {
    struct T { int a = 1; template <class U = int> constexpr T() {} };
    struct M { T t; int q; };
    struct Dm { T t = T(); T u{}; int k; };
    constexpr T t0;
    constexpr T t1{};
    constexpr T t2 = {};
    constexpr M m0{};
    constexpr M m1[2] = {};
    constexpr T t3[3] = {};
    constexpr T t4[2];
    constexpr Dm dm{};
    static_assert(t0.a == 1 && t1.a == 1 && t2.a == 1 && m0.t.a == 1 && m0.q == 0);
    static_assert(m1[1].t.a == 1 && t3[2].a == 1 && t4[1].a == 1 && dm.t.a == 1 && dm.u.a == 1);
    constexpr int f() { M *p = new M{}; int r = p->t.a; delete p; T *q = new T[2](); r += q[1].a; delete[] q; return r; }
    static_assert(f() == 2);
} // namespace constant
/* [dcl.init]/17.6.2.2: an element without an expression is value-initialized,
   by an explicit constructor too, from parentheses */
struct Explicit {
    int v;
    explicit Explicit() : v(3) {}
};
struct ExplicitTemplate {
    int v;
    template <class U = int> explicit ExplicitTemplate() : v(4) {}
};
struct Parenthesized {
    int i;
    Explicit e;
    ExplicitTemplate t;
};
static_assert(requires { Parenthesized(1); });
int main()
{
    Parenthesized one(1);
    Parenthesized *two = new Parenthesized(2);
    if (one.e.v != 3 || one.t.v != 4 || two->i != 2 || two->e.v != 3 ||
        two->t.v != 4)
        return 15;
    M x{}; T y[2] = {}; M z[2] = {}; D d{5}; BT b{}; N n{}; Holds h; M *p = new M{}; T *py = new T[2]{};
    if (x.t.a != 1 || x.q != 0) return 1;
    if (y[0].a != 1 || y[1].a != 1) return 2;
    if (z[1].t.a != 1) return 3;
    if (d.t.a != 1 || d.n != 5) return 4;
    if (b.a != 1) return 5;
    if (n.m.t.a != 1) return 6;
    if (h.m.t.a != 1) return 7;
    if (p->t.a != 1) return 8;
    if (py[1].a != 1) return 9;
    if (s.t.a != 1 || sy[1].a != 1) return 10;
    if (M{}.t.a != 1) return 11;
    alignas(K) unsigned char raw[sizeof(K)];
    memset(raw, 3, sizeof raw);
    if ((new (raw) K)->v.a != 7) return 12;
    memset(raw, 3, sizeof raw);
    if ((new (raw) KI)->v.a != 7) return 13;
    MV mv{}; if (mv.v.a != 7) return 14;
    return 0;
}
