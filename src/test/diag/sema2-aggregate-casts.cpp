/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [expr.static.cast]/4 with [impl.clang]: a cast to an aggregate whose first
   element the operand does not convert to */
struct a {}; struct b { int x; }; struct c { c(int); }; void h();
void f() { a(1); }
void f1() { a(h()); }
void f2() { b(h()); }
void f3() { c(h()); }
void f4() { b{h()}; }
void f5() { a(1, 2); }
void f6() { b(1, 2); }
void f7() { a x(h()); }
void f8() { b x(h()); }
void f9() { c x(h()); }
void g1() { (a)h(); }
void g2() { static_cast<b>(h()); }
