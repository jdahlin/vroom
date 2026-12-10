/* diag-flags: -std=c++11 */
/* [class.virtual]/17: a deleted function shall not override one that is
   not deleted, nor the reverse, checked against the direct bases'; an
   implicit destructor deleted by a subobject's inaccessible destructor
   counts; the classes stay usable (clang goes on) */
/* diag-differs: clang points at the class name */
class NoDestroy { ~NoDestroy(); };
struct A { virtual ~A(); virtual void a(); virtual void b() = delete; };
struct B : A { NoDestroy x; };
struct D : B { ~D(); };
struct F : B { };
struct C : A { virtual void a() = delete; virtual void b(); };
struct E : A { virtual void a(); virtual void b() = delete; };
struct G { virtual void f() = delete; };
struct H { virtual void f(); };
struct I : G, H { void f() = delete; };
B *p = (D *)0;
E *q = 0;
