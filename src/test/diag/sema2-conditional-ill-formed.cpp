/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [expr.cond], [expr.type]/3: what a conditional and the comparisons
   refuse */
struct A { int v; };
struct B : A {};
struct C : A {};
struct D : B, C {};
struct S { unsigned a : 3; unsigned b : 5; } s;
struct X { X(); };
struct AmbA;
struct AmbB { operator AmbA(); };
struct AmbA { AmbA(AmbB); };
struct Deleted { Deleted(); Deleted(const Deleted &) = delete; };

void related(bool q, A a, D d, A *pa, D *pd, B *pb, C *pc)
{
    auto x1 = q ? a : d;
    auto x2 = q ? pa : pd;
    auto x3 = q ? pb : pc;
    bool x4 = pa == pd;
    bool x5 = pb < pc;
}

void operands(bool q, int *ip, char *cp, void *vp, void (*fp)(), int i,
              AmbA a, AmbB b, X x, Deleted t)
{
    auto a1 = q ? ip : cp;
    auto a2 = q ? ip : 1;
    auto a3 = q ? vp : fp;
    auto a4 = q ? void() : 1;
    auto a5 = q ? 1 : void();
    auto a6 = q ? a : b;
    auto a7 = q ? x : i;
    auto a8 = q ? t : Deleted();
    auto a9 = x ? 1 : 2;
    bool b1 = ip < nullptr;
    bool b2 = ip < 0;
    bool b3 = nullptr < nullptr;
    bool b4 = ip == cp;
}

void bit_fields(bool q)
{
    unsigned *p = &(q ? s.a : s.b);
    unsigned &r = q ? s.a : s.b;
    int n = sizeof(q ? s.a : s.b);
    (q ? s.a : s.b) = 1;
    (q ? s.a : s.b)++;
}
