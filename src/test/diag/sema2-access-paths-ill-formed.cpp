/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [class.access.base]/4, /5 and [class.protected]/1: a member named
   through a private or protected base, a conversion to an inaccessible
   base, a protected member through another class's object */
struct B0 { int x; };
struct D0 : private B0 {};
int f0(D0 &d) { return d.x; }
struct B { int x; };
struct D : private B { void in(); };
int f(B*);
int g(D* d) { return f(d); }
B &r(D &d) { return d; }
void D::in() { f(this); B &b = *this; (void)b; }
struct P { protected: int y; };
struct Q : P { int get() { return y; } int other(P &p) { return p.y; } };
struct E : protected B {};
struct F : E { int h() { return x; } };
int k(F &f) { return f.x; }
