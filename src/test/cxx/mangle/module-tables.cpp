/* [impl.clang] the virtual tables of a module's classes and its initializer, _ZGI */
// MANGLE: _ZGIW1V
// MANGLE: _ZGVW1V2stIiE
// MANGLE: _ZGVW1V3cnt
// MANGLE: _ZNW1V11NotExported1zEv
// MANGLE: _ZNW1V11NotExportedC2Ev
// MANGLE: _ZNW1V1A1fEv
// MANGLE: _ZNW1V1AD0Ev
// MANGLE: _ZNW1V1AD1Ev
// MANGLE: _ZNW1V1AD2Ev
// MANGLE: _ZNW1V1D1fEv
// MANGLE: _ZNW1V1DD0Ev
// MANGLE: _ZNW1V1DD2Ev
// MANGLE: _ZNW1V1K1kEv
// MANGLE: _ZNW1V2TTIiE1gEv
// MANGLE: _ZNW1V2TTIiEC2Ev
// MANGLE: _ZTIW1V11NotExported
// MANGLE: _ZTIW1V1A
// MANGLE: _ZTIW1V1D
// MANGLE: _ZTIW1V1K
// MANGLE: _ZTIW1V2TTIiE
// MANGLE: _ZTSW1V11NotExported
// MANGLE: _ZTSW1V1A
// MANGLE: _ZTSW1V1D
// MANGLE: _ZTSW1V1K
// MANGLE: _ZTSW1V2TTIiE
// MANGLE: _ZTVW1V11NotExported
// MANGLE: _ZTVW1V1A
// MANGLE: _ZTVW1V1D
// MANGLE: _ZTVW1V1K
// MANGLE: _ZTVW1V2TTIiE
// MANGLE: _ZW1V2stIiE
// MANGLE: _ZW1V3arr
// MANGLE: _ZW1V3cnt
// MANGLE: _ZW1V3usev
// MANGLE: _ZW1V4sidev
// MANGLE: _ZW1V4tdefS_4Tdef
// MANGLE: _ZW1V5takesPFiS_4TdefE
// MANGLE: _ZW1VDC3sb13sb2E
export module V;
int side();
export struct A { virtual void f() {} virtual ~A() {} int x = 1; };
export struct K { virtual void k(); };
struct NotExported { virtual int z() { return 1; } };
export struct D : A { void f() override {} };
export inline int cnt = side();
export template <class T> struct TT { virtual T g() { return T(); } };
template <class T> int st = side();
export int use() { return st<int> + TT<int>().g() + NotExported().z(); }
static int hidden = side();
namespace { struct Loc { virtual void q() {} }; Loc loc; }
extern "C" { int cvar = 3; int cfn(); }
extern "C++" struct Global { virtual void g() {} };
enum { anonenum = 3 };
typedef struct { int a; } Tdef;
void tdef(Tdef) {}
export using Fn = int (*)(Tdef);
void takes(Fn) {}
int arr[3];
struct P2 { int a, b; }; auto [sb1, sb2] = P2{1, 2};
