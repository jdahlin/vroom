/* [impl.clang] the module's name in the symbols of what is attached to a named module: before the name of a namespace's member, each beginning of the module's name a substitution candidate; none on a member of a class, nor in the global module */
// MANGLE: _ZGIW1MW3subW1x
// MANGLE: _ZN12_GLOBAL__N_13hidEW1MW3subW1x1S
// MANGLE: _ZN1N1KW1MW3subW1x2enENS0_S3_1EE
// MANGLE: _ZN1N1KW1MW3subW1x4deepENS_S3_1TE
// MANGLE: _ZN1NW1MW3subW1x2ngENS_S2_1TES2_1S1G
// MANGLE: _ZN1NW1MW3subW1x2ntENS_S2_1TE
// MANGLE: _ZNKW1MW3subW1x3lamMUliE_clEi
// MANGLE: _ZNW1MW3subW1x1S1vEv
// MANGLE: _ZNW1MW3subW1x1S2In1hES3_
// MANGLE: _ZNW1MW3subW1x1S2stE
// MANGLE: _ZNW1MW3subW1x1S6methodEPS2_S2_
// MANGLE: _ZNW1MW3subW1x1SC1Ev
// MANGLE: _ZNW1MW3subW1x1SC2ERKS2_
// MANGLE: _ZNW1MW3subW1x1SC2Ev
// MANGLE: _ZNW1MW3subW1x1SD1Ev
// MANGLE: _ZNW1MW3subW1x1SD2Ev
// MANGLE: _ZNW1MW3subW1x1SplES2_
// MANGLE: _ZNW1MW3subW1x1VIiE3getEv
// MANGLE: _ZNW1MW3subW1x1VIS1_1SE3getEv
// MANGLE: _ZTHW1MW3subW1x2tl
// MANGLE: _ZTIW1MW3subW1x1S
// MANGLE: _ZTSW1MW3subW1x1S
// MANGLE: _ZTVW1MW3subW1x1S
// MANGLE: _ZTWW1MW3subW1x2tl
// MANGLE: _ZW1MW3subW1x1c
// MANGLE: _ZW1MW3subW1x1d
// MANGLE: _ZW1MW3subW1x1fv
// MANGLE: _ZW1MW3subW1x1gi
// MANGLE: _ZW1MW3subW1x1x
// MANGLE: _ZW1MW3subW1x1y
// MANGLE: _ZW1MW3subW1x2alS1_1SPS2_RKS2_
// MANGLE: _ZW1MW3subW1x2ccITkS1_2CniEvT_
// MANGLE: _ZW1MW3subW1x2ctILS1_5Color0EEvv
// MANGLE: _ZW1MW3subW1x2fpPFvS1_1SEMN1NS1_1TES2_
// MANGLE: _ZW1MW3subW1x2tfIiET_S3_S1_1VIS3_E
// MANGLE: _ZW1MW3subW1x2tl
// MANGLE: _ZW1MW3subW1x3colS1_5Color
// MANGLE: _ZW1MW3subW1x3lam
// MANGLE: _ZW1MW3subW1x3lclv
// MANGLE: _ZW1MW3subW1x3usev
// MANGLE: _ZW1MW3subW1x3utlv
// MANGLE: _ZW1MW3subW1x4privv
// MANGLE: _ZW1MW3subW1x5calllv
// MANGLE: _ZW1MW3subW1xdlPvPS1_1S
// MANGLE: _ZW1MW3subW1xli2_uy
// MANGLE: _ZW1MW3subW1xmiS1_1SS2_
// MANGLE: _ZZW1MW3subW1x3lclvEN1L1zEv
module;
void *operator new(__SIZE_TYPE__);
struct G {};
int init();
export module M.sub.x;
export int f();
int f() { return 1; }
int g(int) { return 1; }
export struct S { int m; S(); ~S(); int method(S *, S); static int st; struct In { void h(In); }; virtual void v(); S operator+(S); };
S::S() {} S::~S() {} int S::method(S *, S) { return 0; } int S::st = init(); void S::In::h(In) {} void S::v() {} S S::operator+(S) { return *this; }
export namespace N { struct T {}; void ng(T, S, G) {} T nt(T a) { return a; } namespace K { void deep(T) {} enum E { e1 }; void en(E) {} } }
namespace { int hid(S) { return 0; } }
static int st2() { return 1; }
export int use() { return hid(S()) + st2(); }
export template <class A> struct V { A a; A get(); struct Q { int z(); }; };
template <class A> A V<A>::get() { return a; }
export template <class A> A tf(A a, V<A>) { return a; }
template struct V<int>;
template int tf(int, V<int>);
template struct V<S>;
export int x = init();
int y = init();
export const int c = 5;
const int d = init();
export inline int il() { static int q = init(); return q; }
inline int notused() { return 1; }
export inline int iv = 3;
inline int ivnot = 4;
export extern "C" int cf() { return 2; }
export extern "C++" int cppf() { return 2; }
export S operator-(S a, S) { return a; }
export S operator""_u(unsigned long long) { return S(); }
export auto lam = [](int i) { return i; };
export int calll() { return lam(1); }
export using Al = S;
export void al(Al, Al *, const Al &) {}
export void fp(void (*)(S), S N::T::*) {}
export thread_local int tl = init();
export int utl() { return tl; }
export void operator delete(void *, S *) {}
export enum class Color { red };
export void col(Color) {}
export template <Color C> void ct() {}
template void ct<Color::red>();
export template <class T> concept Cn = true;
export template <Cn T> void cc(T) {}
template void cc(int);
export struct { int a; } anon;
export void lcl() { struct L { static void z() {} }; L::z(); }
module :private;
int priv() { return 3; }
