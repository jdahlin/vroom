/* [dcl.fct.default]/4: a friend declaration with a default argument shall
   be a definition and the function's only declaration; the definition's
   default argument serves a call found by argument-dependent lookup */
/* diag-differs: clang adds notes at the previous declarations */
void f(int, int, int = 0);
struct A {
  friend void f(int, int = 0, int);
  friend void h(int, int, int = 0);
  friend void i(int, int, int = 0) {}
  friend void j(A, A, int = 0) {}
};
void i(int, int, int);
void q() { j(A(), A()); }
