/* diag-vxx-flags: -ferror-limit=0 -std=c++20  */
/* [conv]/5, [stmt.switch]/2, [dcl.array]/1, [dcl.enum]/5, [dcl.dcl]/6: objects
   of classes where an integral constant, a switch condition or a condition
   is expected */
struct N { }; 
struct E { explicit constexpr operator int() const { return 1; } }; 
struct T { operator int() const; operator long() const; };
struct C { constexpr operator int() const { return 2; } }; 
struct B { constexpr operator bool() const { return true; } };
struct D { constexpr operator double() const { return 2; } };
void f0(N n, E e, T t, C c, D d) { switch (n) { } }
void f1(N n, E e, T t, C c, D d) { switch (e) { } }
void f2(N n, E e, T t, C c, D d) { switch (t) { } }
void f3(N n, E e, T t, C c, D d) { switch (d) { } }
void f4(N n, E e, T t, C c, D d) { int z(e); }
void f5(N n, E e, T t, C c, D d) { int z = e; }
void f6(N n, E e, T t, C c, D d) { (void)(n ? 1 : 2); }
void f7(N n, E e, T t, C c, D d) { n[1]; }
void f8(N n, E e, T t, C c, D d) { e.operator long(); }
void f9(N n, E e, T t, C c, D d) { switch (1) { case C(): ; } }
void f10(N n, E e, T t, C c, D d) { switch (1) { case E(): ; } }
void f11(N n, E e, T t, C c, D d) { switch (1) { case N(): ; } }
int a1[N()];
int a2[E()];
int a3[T()];
int a4[C()];
int a5[D()];
enum { x1 = N() };
enum { x2 = E() };
enum { x3 = T() };
enum { x4 = C() };
enum : int { x5 = C() };
enum : int { x6 = E() };
enum : int { x7 = N() };
static_assert(E());
static_assert(N());
static_assert(B());
static_assert(C());
