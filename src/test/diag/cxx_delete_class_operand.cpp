/* [expr.delete]/1: an operand of class type needs a single non-explicit
   conversion function to a pointer to object type, and a complete class */
/* diag-differs: clang's notes at the conversion functions and the class */
struct X0 { };
struct X1 { operator int*(); operator float(); };
struct X2 { operator int*(); operator float*(); };
struct A;
extern A a;
void f(X0 x0, X1 x1, X2 x2) {
  delete x0;
  delete x1;
  delete x2;
  delete a;
}
