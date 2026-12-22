/* diag-vxx-flags: -std=c++20 -fsema2 -fexceptions -fsyntax-only */
/* [class.copy.elision]/3: a returned variable is moved: a deleted or private
   function chosen for that is an error, no reason to copy;
   [dcl.fct.def.general]/2, [basic.def]/5: incomplete types */
struct A2 { A2(); A2(const A2 &); private: A2(A2 &&); };
A2 t1() { A2 a; return a; }
A2 t2() { A2 a; return static_cast<A2&&>(a); }
struct C {}; struct B1 { B1(C &); B1(C &&) = delete; };
B1 t3() { C c; return c; }
B1 t4() { C c; return static_cast<C&&>(c); }
struct D1 { operator C() const &; operator C() && = delete; };
C t5() { D1 b; return b; }
void t6() { D1 b; C c = static_cast<D1&&>(b); }
void t7() { C c; B1 b = static_cast<C&&>(c); }
class a1;
a1 plain() { throw 1; }
template <class b> void f() { b d; }
template <class b> b h() { throw 1; }
void t(){ f<a1>(); }
void u(){ h<a1>(); }
struct M {}; struct T { T(M (&)()) = delete; T(M (&&)()); };
M make();
T t8() { M (&&r)() = static_cast<M (&&)()>(make); return r; }
