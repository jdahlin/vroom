/*
 * What Microsoft's tables hold (doc/SPEC-msvc-mangling.md, [msvc.table]), as cl.exe 19.52's objects do: code of either
 * compiler calls, casts and destroys the other's objects by them.
 * TARGET: x86_64-pc-windows-msvc
 * LEVEL: -O0
 * FLAGS: -fno-exceptions
 * MATCH: "??_7Two@@6BA@@@": ^[^?]*\?f@A@@UEAAHH@Z"[^?]*\?f@A@@UEAAHXZ"[^?]*\?g@Two@@UEAAHXZ"[^?]*\?\?_ETwo@@UEAAPEAXI@Z"[^?]*\?more@Two@@UEAAXXZ"
 * MATCH: "??_7Two@@6BB@@@": ^[^?]*\?h@Two@@UEAAXXZ"
 * MATCH: "??_7V@@6B@": ^[^?]*\?f@A@@UEAAHH@Z"[^?]*\?f@V@@\$4PPPPPPPM@A@EAAHXZ"[^?]*\?g@A@@UEAAHXZ"[^?]*\?\?_EV@@\$4PPPPPPPM@A@EAAPEAXI@Z"
 * MATCH: "??_R2Two@@8": ^[^?]*\?\?_R1A@\?0A@EA@Two@@8"[^?]*\?\?_R1A@\?0A@EA@A@@8"[^?]*\?\?_R1BA@\?0A@EA@B@@8"[^?]*\.zero.4
 * TEXT: "?call@@YAHPEAUA@@@Z": movq	16\(%r..\)
 * TEXT: "?adjusted@@YAHPEAUTwo@@@Z": callq	"\?g@A@@UEAAHXZ"
 * TEXT: "?destroy@@YAXPEAUA@@@Z": movl	\$1, %edx
 * TEXT: "?destroy@@YAXPEAUA@@@Z": movq	24\(%r..\)
 * TEXT: "?is_two@@YA_NPEAUA@@@Z": callq	__RTDynamicCast
 */
struct A { virtual int f(); virtual int f(int); virtual int g(); virtual ~A(); int a; };
struct B { virtual void h(); int b; };
struct Two : A, B { Two() {} int g() override; void h() override; virtual void more(); };
struct V : virtual A { V() {} int f() override; int v; };
Two two;
V v;
int call(A *a) { return a->g(); }
int adjusted(Two *t) { return t->A::g() + t->g(); }
void destroy(A *a) { delete a; }
bool is_two(A *a) { return dynamic_cast<Two *>(a); }
