/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-requires: os!=windows */
/* (not on Windows: sema2 lowers no pointer to member of the Microsoft ABI) */
/* [ext:gnu_conditional_omitted]: a ?: b of pointers to member functions; a
   is evaluated once */
template <class V> V pick(V a, V b) { return a ?: b; }
static int called;
struct S { int v; int m() { return v + 1; } virtual int n() { return v + 2; } };
struct D : S {};
typedef int (S::*F)();
typedef int (D::*G)();
F function(F f) { called++; return f; }
F held = &S::m;
static int members()
{
    S s; s.v = 10; D d; d.v = 20;
    F none = nullptr;
    if ((s.*(function(&S::m) ?: &S::n))() != 11 || called != 1) return 1;
    if ((s.*(function(none) ?: &S::n))() != 12 || called != 2) return 2;
    if ((s.*(none ?: held))() != 11) return 3;
    F a = held ?: &S::n;
    if ((s.*a)() != 11) return 4;
    G g = nullptr;
    G h = function(&S::n) ?: g;
    if ((d.*h)() != 22 || called != 3) return 5;
    if ((s.*pick(none, held))() != 11) return 6;
    const F &r = none ?: held;
    F &l = held ?: none;
    if (&l != &held || (s.*r)() != 11) return 7;
    if (!(function(&S::m) ?: none) || called != 4) return 8;
    return 0;
}
int main()
{
    return members();
}
