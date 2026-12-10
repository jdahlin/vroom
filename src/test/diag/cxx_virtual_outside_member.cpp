/* [dcl.fct.spec]/2: virtual only in the initial declaration of a
   non-static member function */
/* diag-differs: clang words it "'virtual' can only be specified inside the class definition" */
struct A { virtual void f(); };
virtual void A::f() {}
struct B { friend virtual void A::f(); };
