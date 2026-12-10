/* [class.ctor]/1, [class.dtor]/1: the injected-class-name, not a
   typedef-name of the class (cwg298) */
/* diag-differs: clang words them "a type specifier is required" and "destructor cannot be declared using a typedef" */
struct A { A(); ~A(); };
typedef A B;
typedef const A C;
B::B() {}
B::A() {}
C::~C() {}
