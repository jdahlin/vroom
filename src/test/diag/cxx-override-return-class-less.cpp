/* diag-flags: -x c++ -std=c++20 */
/* [class.virtual]/8: an override whose return type is no class is reported,
   not an internal error in the secondary vtable's return adjustment */
struct A { virtual void a(); };
struct B { virtual B* f(); };
struct D : A, B { int f(); };
