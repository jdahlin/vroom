/* [dcl.fct.def.general]/2: a function definition's parameter or return
   type is no abstract class; a declaration's may be */
/* diag-differs: clang words it "parameter type 'Abs' is an abstract class" */
struct Abs { virtual void x() = 0; };
void d(Abs);
void e(Abs) {}
struct C { C(Abs); void m(Abs) {} };
struct Q { operator Abs() { __builtin_unreachable(); } };
