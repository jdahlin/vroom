// [class.copy.ctor]/10, /11, [class.copy.assign]/7, /9: which implicit and
// defaulted members are deleted, trivial and non-throwing
extern "C" int printf(const char *, ...);
struct P2 { double d; };
struct T { T() = default; T(const T &) = default; T(T &&) = default; T &operator=(const T &) = default; T &operator=(T &&) = default; ~T() = default; int a = 1; double d = 2; };
struct NC { NC() = default; NC(const NC &) = delete; NC(NC &&) { } };
struct MO { MO() = default; MO(MO &&o) noexcept : p(o.p) { o.p = 0; } MO &operator=(MO &&o) noexcept { p = o.p; o.p = 0; return *this; } int p = 7; };
struct HasMO { MO m; int k = 3; };
struct Ref { int &r; };
struct Cst { const int c = 1; };
struct VB { virtual ~VB() {} int v = 5; };
struct Tmpl { template <class X> Tmpl(X &&) { printf("tmpl\n"); } Tmpl() {} int z = 4; };
struct NonConst { NonConst() {} NonConst(NonConst &o) : q(o.q + 1) {} int q = 0; };
struct HNC { NonConst n; };
struct Mut { mutable NonConst n; };
struct Arr { int a[4]; P2 t[2]; };
template <class T> struct Holder { T v; };
#define P(x) printf("%s %d\n", #x, (int)(x))
int main()
{
    P(__is_trivially_copyable(T)); P(__is_trivially_copyable(NC)); P(__is_trivially_copyable(MO));
    P(__is_trivially_copyable(HasMO)); P(__is_trivially_copyable(Ref)); P(__is_trivially_copyable(Cst));
    P(__is_trivially_copyable(VB)); P(__is_trivially_copyable(Tmpl)); P(__is_trivially_copyable(HNC));
    P(__is_trivial(T)); P(__is_trivial(Ref)); 
    P(__is_constructible(NC, const NC &)); P(__is_constructible(NC, NC));
    P(__is_constructible(HasMO, const HasMO &)); P(__is_constructible(HasMO, HasMO));
    P(__is_constructible(HNC, const HNC &)); P(__is_constructible(HNC, HNC &));
    P(__is_assignable(Ref &, const Ref &)); P(__is_assignable(Cst &, const Cst &)); P(__is_constructible(Ref, const Ref &));
    P(__is_assignable(HasMO &, HasMO)); P(__is_assignable(HasMO &, const HasMO &));
    P(__is_nothrow_constructible(HasMO, HasMO)); P(__is_nothrow_constructible(NC, NC)); P(__is_nothrow_constructible(T, const T &));
    P(__is_trivially_constructible(T, const T &)); P(__is_trivially_constructible(MO, MO)); P(__is_trivially_assignable(T &, const T &));
    P(__is_constructible(VB, VB)); P(__is_constructible(Mut, const Mut &));
    HasMO a; HasMO b = Holder<HasMO>().v; Holder<HasMO> hh; a = Holder<HasMO>().v;
    printf("%d %d %d\n", a.m.p, b.m.p, b.k);
    
    printf("%d %d\n", a.m.p, b.m.p);
    HNC h; HNC i = h; printf("%d\n", i.n.q);
    Tmpl t; const Tmpl ct; Tmpl u = t; Tmpl w = ct; printf("%d %d\n", u.z, w.z);
    Arr s; Arr r; r.a[3] = 4; r.a[2] = 5; r.t[1].d = 3; s = r; Arr q = r; printf("%d %g\n", q.a[2], q.t[1].d); printf("%d %g\n", s.a[3], s.t[1].d);
     printf("%d\n", r.a[2]);
    VB x; VB y = x; x.v = 9; y = x; printf("%d\n", y.v);
}
