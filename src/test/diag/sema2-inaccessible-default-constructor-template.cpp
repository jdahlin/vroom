/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [class.base.init]/9: a base or member is default-initialized by a
   constructor template's specialization the constructor may not use */
class X { template <class U = int> X() {} };
struct M { X x; M() {} };
struct B : X { B() {} };
class P { protected: template <class U = int> P() {} };
struct MP { P p; MP() {} };
struct A { X x[2]; A() {} };
template <class T> struct TM { T x; TM() {} };
TM<X> tm;
struct Del { template <class U = int> Del() = delete; };
struct MD { Del d; MD() {} };
struct BD : Del { BD() {} };
struct Impl { X x; }; Impl impl;
