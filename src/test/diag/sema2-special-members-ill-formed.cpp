/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [class.base.init]/9, [class.default.ctor]/2 and [class.copy.assign]/7
   decided by one rule per subobject (rules/class/special-members.cpp):
   a written constructor that leaves a reference, a const member or a
   subobject without a usable default constructor uninitialized; an
   implicit default constructor or copy assignment operator deleted by a
   base or a member, with clang's notes down to the reason */
struct R { int &r; R() {} };
struct C { const int x; C() {} };
struct C2 { const int a[2]; C2() {} };
struct Priv { private: Priv(); };
struct Prot { protected: Prot(); };
struct NoDef { NoDef(int); };
struct U1 { Priv p; U1() {} };
struct U2 : Priv { U2() {} };
struct U4 { Prot p; U4() {} };
struct A2 { Prot p; };
void a2() { A2 a; }
struct A3 : Priv {};
void a3() { A3 a; }
struct A5 : NoDef {};
void a5() { A5 a; }
struct Fr { private: Fr(); friend struct U7; };
struct A8 { Fr f; };
void a8() { A8 a; }
struct AR { int &r; };
struct BR : AR {};
void f(BR &x, BR &y) { x = y; }
struct CC { int x; };
struct DC { const CC c; };
void g(DC &x, DC &y) { x = y; }
struct R2 { int &r; };
struct H2 { R2 m; };
void f2(H2 &a, H2 &b) { a = b; }
struct Mv { Mv &operator=(Mv &&); };
struct K { Mv m; };
void g2(K &a, K &b) { a = b; }
struct MC { MC(MC &&); };
struct L : MC {};
void h2(L &a, L &b) { a = b; }
union U { const int c; float f; };
void u2(U &a, U &b) { a = b; }
struct Arr { const int a[2]; };
void k2(Arr &a, Arr &b) { a = b; }
/* (not yet: the implicit assignment calling a member's own operator=) */
struct M { int v; M &operator=(const M &o) { v = o.v; return *this; } };
struct HM { M m; };
void m(HM &a, HM &b) { a = b; }
