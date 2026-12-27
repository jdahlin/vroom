// Template arguments that are values: integers, addresses, members, class objects, packs ([msvc.template]).
struct A { int x, y; int f(); static int s; }; struct B { int z; int g(); }; struct C : A, B { int c; int h(); };
struct I; struct P { char c; };
template<int A::*M> struct DA { void m() {} }; template<int (A::*M)()> struct FA { void m() {} };
template<int C::*M> struct DC { void m() {} }; template<int (C::*M)()> struct FC { void m() {} };
template<int I::*M> struct DI { void m() {} }; template<int (I::*M)()> struct FI { void m() {} };
template<auto M> struct AU { void m() {} };
template<int A::*M> void da() {} template<int (A::*M)()> void fa() {}
template<int C::*M> void dc() {} template<int (C::*M)()> void fc() {}
template<auto M> void au() {}
template<int *P> void ip() {} template<const int &R> void ir() {} template<void (*F)()> void fp() {}
template<unsigned long long U> void ull() {} template<long long U> void ll() {} template<unsigned U> void u() {} template<char U> void ch() {} template<bool U> void bo() {}
int gi; const int ci = 3; void vf() {} enum E { e1 = -3 }; enum class F : unsigned char { f = 255 };
template<E V> void en() {} template<F V> void ef() {}
struct Lit { int a; char b; double d; }; template<Lit L> void lit() {}
struct Arr { int a[3]; }; template<Arr L> void arr() {}
union Un { int a; long b; }; struct WithU { Un u; }; template<WithU L> void wu() {}
template<class...T> void pk(T...) {} template<int...N> void pn() {} template<template<class> class TT> void tt() {} template<class T> struct X1 {}; template<class T> using Al = X1<T>;
void all() {
  DA<&A::y>().m(); DA<nullptr>().m(); FA<&A::f>().m(); FA<nullptr>().m();
  DC<&C::c>().m(); DC<nullptr>().m(); FC<&C::h>().m(); FC<nullptr>().m();
  DI<nullptr>().m(); FI<nullptr>().m();
  AU<&A::x>().m(); AU<&A::f>().m(); AU<3>().m(); AU<'c'>().m(); AU<&gi>().m(); AU<vf>().m(); AU<nullptr>().m();
  da<&A::x>(); da<nullptr>(); fa<&A::f>(); fa<nullptr>(); dc<&C::c>(); dc<nullptr>(); fc<&C::h>(); fc<nullptr>();
  au<&A::x>(); au<&A::f>(); au<3>(); au<3.5>(); au<2.5f>(); au<&gi>(); au<vf>(); au<nullptr>(); au<e1>(); au<F::f>();
  ip<&gi>(); ip<nullptr>(); ip<&A::s>(); ir<ci>(); fp<vf>(); fp<nullptr>();
  ull<~0ull>(); ull<1>(); ull<1ull<<63>(); ll<-1>(); ll<(-0x7fffffffffffffffll-1)>(); u<~0u>(); ch<'a'>(); ch<(char)-1>(); bo<true>(); bo<false>();
  en<e1>(); ef<F::f>(); lit<Lit{1,2,3.5}>(); arr<Arr{{1,2,3}}>(); wu<WithU{{1}}>(); wu<WithU{.u={.b=2}}>();
  pk(); pk(1); pk(1,2.0,'c'); pn<>(); pn<1,2,-3>(); tt<X1>(); tt<Al>();
}

namespace parameter_object {
struct X { int v; };
template <const X &r> int value() { return r.v; }
template <X x> int through() { return value<x>(); }
int both() { return through<X{1}>() + through<X{2}>(); }
}
// MANGLE: ??$value@$1??__N2UX@parameter_object@@H00@@@parameter_object@@YAHXZ
// MANGLE: ??$value@$1??__N2UX@parameter_object@@H01@@@parameter_object@@YAHXZ
// MANGLE: ??__N2UX@parameter_object@@H01@@
// MANGLE: ??$arr@$2UArr@@3H00@01@02@@@@@YAXXZ
// MANGLE: ??$au@$M$$T0A@@@YAXXZ
// MANGLE: ??$au@$MH02@@YAXXZ
// MANGLE: ??$au@$MMAEACAAAAA@@@YAXXZ
// MANGLE: ??$au@$MNBEAAMAAAAAAAAAAAA@@@YAXXZ
// MANGLE: ??$au@$MP6AXXZ1?vf@@YAXXZ@@YAXXZ
// MANGLE: ??$au@$MP8A@@EAAHXZ1?f@1@QEAAHXZ@@YAXXZ
// MANGLE: ??$au@$MPEAH1?gi@@3HA@@YAXXZ
// MANGLE: ??$au@$MPEQA@@H0A@@@YAXXZ
// MANGLE: ??$au@$MW4E@@0?2@@YAXXZ
// MANGLE: ??$au@$MW4F@@0PP@@@YAXXZ
// MANGLE: ??$bo@$00@@YAXXZ
// MANGLE: ??$bo@$0A@@@YAXXZ
// MANGLE: ??$ch@$0?0@@YAXXZ
// MANGLE: ??$ch@$0GB@@@YAXXZ
// MANGLE: ??$da@$0?0@@YAXXZ
// MANGLE: ??$da@$0A@@@YAXXZ
// MANGLE: ??$dc@$0?0@@YAXXZ
// MANGLE: ??$dc@$0M@@@YAXXZ
// MANGLE: ??$ef@$0PP@@@YAXXZ
// MANGLE: ??$en@$0?2@@YAXXZ
// MANGLE: ??$fa@$0A@@@YAXXZ
// MANGLE: ??$fa@$1?f@A@@QEAAHXZ@@YAXXZ
// MANGLE: ??$fc@$0A@@@YAXXZ
// MANGLE: ??$fc@$H?h@C@@QEAAHXZA@@@YAXXZ
// MANGLE: ??$fp@$0A@@@YAXXZ
// MANGLE: ??$fp@$1?vf@@YAXXZ@@YAXXZ
// MANGLE: ??$ip@$0A@@@YAXXZ
// MANGLE: ??$ip@$1?gi@@3HA@@YAXXZ
// MANGLE: ??$ip@$1?s@A@@2HA@@YAXXZ
// MANGLE: ??$ir@$1?ci@@3HB@@YAXXZ
// MANGLE: ??$lit@$2ULit@@H00D01NBEAAMAAAAAAAAAAAA@@@@YAXXZ
// MANGLE: ??$ll@$0?0@@YAXXZ
// MANGLE: ??$ll@$0?IAAAAAAAAAAAAAAA@@@YAXXZ
// MANGLE: ??$pk@$$V@@YAXXZ
// MANGLE: ??$pk@H@@YAXH@Z
// MANGLE: ??$pk@HND@@YAXHND@Z
// MANGLE: ??$pn@$00$01$0?2@@YAXXZ
// MANGLE: ??$pn@$S@@YAXXZ
// MANGLE: ??$tt@$$YAl@@@@YAXXZ
// MANGLE: ??$tt@UX1@@@@YAXXZ
// MANGLE: ??$u@$0PPPPPPPP@@@YAXXZ
// MANGLE: ??$ull@$00@@YAXXZ
// MANGLE: ??$ull@$0?0@@YAXXZ
// MANGLE: ??$ull@$0?IAAAAAAAAAAAAAAA@@@YAXXZ
// MANGLE: ??$wu@$2UWithU@@7TUn@@a@00@@@@YAXXZ
// MANGLE: ??$wu@$2UWithU@@7TUn@@b@01@@@@YAXXZ
// MANGLE: ?all@@YAXXZ
// MANGLE: ?gi@@3HA
// MANGLE: ?m@?$AU@$M$$T0A@@@QEAAXXZ
// MANGLE: ?m@?$AU@$MD0GD@@@QEAAXXZ
// MANGLE: ?m@?$AU@$MH02@@QEAAXXZ
// MANGLE: ?m@?$AU@$MP6AXXZ1?vf@@YAXXZ@@QEAAXXZ
// MANGLE: ?m@?$AU@$MP8A@@EAAHXZ1?f@1@QEAAHXZ@@QEAAXXZ
// MANGLE: ?m@?$AU@$MPEAH1?gi@@3HA@@QEAAXXZ
// MANGLE: ?m@?$AU@$MPEQA@@H0A@@@QEAAXXZ
// MANGLE: ?m@?$DA@$03@@QEAAXXZ
// MANGLE: ?m@?$DA@$0?0@@QEAAXXZ
// MANGLE: ?m@?$DC@$0?0@@QEAAXXZ
// MANGLE: ?m@?$DC@$0M@@@QEAAXXZ
// MANGLE: ?m@?$DI@$GA@A@?0@@QEAAXXZ
// MANGLE: ?m@?$FA@$0A@@@QEAAXXZ
// MANGLE: ?m@?$FA@$1?f@A@@QEAAHXZ@@QEAAXXZ
// MANGLE: ?m@?$FC@$H?h@C@@QEAAHXZA@@@QEAAXXZ
// MANGLE: ?m@?$FC@$HA@@@QEAAXXZ
// MANGLE: ?m@?$FI@$JA@A@?0@@QEAAXXZ
// MANGLE: ?vf@@YAXXZ
