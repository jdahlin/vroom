/* diag-mode: -c */
//% flags -Wglobal-constructors -Wexit-time-destructors
/* [impl.clang] clang's -Wglobal-constructors and -Wexit-time-destructors (the lowering knows
   which initializations are code): a global constructor, a global destructor, an exit-time
   destructor, also of a block static; not for a constant initializer, a template's variable */
int f();
struct D { ~D(); };
struct C { C(); };
struct T { T() = default; int x = 3; };
int a = f();
D d;
C c;
T t;
constexpr int k = 4;
void g() { static D s; static int q = f(); }
template <class X> struct W { static inline D wd; };
