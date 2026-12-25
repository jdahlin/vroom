/* [abi:closure-types] [impl.clang]: a closure type in the default argument of
   a member template is numbered in the class; the instantiation of a class
   template takes a number for each, so its uses come after them. */
template <int> struct bad { template <class T, auto = [] {}> static void f(T) {} };
template <int> struct bad2 { template <class T, class U=decltype([] {})> static void f(T) {} };
template <int> struct bad3 { template <class T, auto = [] {},auto=[]{}> static void f(T) {} template <class T, auto = [] {}> static void g(T) {}};
struct bad4 { template <class T, auto = [] {}> static void f(T) {} };
template <int> struct bad5 { template <auto = [] {}> struct M{static void f() {}}; template <auto = [] {}>static inline int v=1;  };
int main() { bad<0>::f(0); bad<0>::f(0L); bad<1>::f(0);bad2<0>::f(0); bad3<0>::f(0); bad3<0>::g(0); bad4::f(0);bad5<0>::M<>::f();return bad5<0>::v<>;}
// MANGLE: _ZN3badILi0EE1fIiTnDaXtlNS0_UlvE0_EEEEEvT_
// MANGLE: _ZN3badILi0EE1fIlTnDaXtlNS0_UlvE1_EEEEEvT_
// MANGLE: _ZN3badILi1EE1fIiTnDaXtlNS0_UlvE0_EEEEEvT_
// MANGLE: _ZN4bad2ILi0EE1fIiNS0_UlvE_EEEvT_
// MANGLE: _ZN4bad3ILi0EE1fIiTnDaXtlNS0_UlvE2_EEETnDaXtlNS0_UlvE3_EEEEEvT_
// MANGLE: _ZN4bad3ILi0EE1gIiTnDaXtlNS0_UlvE4_EEEEEvT_
// MANGLE: _ZN4bad41fIiTnDaXtlNS_UlvE_EEEEEvT_
// MANGLE: _ZN4bad5ILi0EE1MIXtlNS0_UlvE1_EEEE1fEv
