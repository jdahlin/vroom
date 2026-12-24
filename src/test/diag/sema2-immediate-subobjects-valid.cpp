/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* P2564R3: a constructor made an immediate function by a default member
   initializer is called by another when that call is constant; a default
   member initializer or default argument that nothing uses invokes nothing:
   no error */
namespace constructors {
void ext();
consteval int id(int x) { return x; }
struct A { int x = 1; int y = id(x); };
struct N { N() { ext(); } };
struct D : A { N n; };
void f() { D d; }
struct D1 : A {}; D1 d1;
struct D2 { A a; }; D2 *d2() { return new D2; }
D2 d2v;
void local() { D1 x; D2 y; D2 z[2]; }
union U { A a; int i; U() : i(1) {} }; U u;
struct An { union { A a; int i; }; An() : i(1) {} }; An an;
struct W { D1 d; W() {} }; W w;
} // namespace constructors
namespace unused {
consteval int allocate();
struct Base { int b = allocate(); };
struct D : Base {};
struct H { D b = D(); };
void g(D d = D());
} // namespace unused
