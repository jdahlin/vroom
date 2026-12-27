/* [impl.clang]: a lambda-expression of a signature is L <closure type> E: one
   at namespace scope a member of its namespace and numbered in the unit, one
   of a class numbered in it, but one of a requires-expression not.  Of an
   alias named with the class's parameters alone nothing is left to write once
   the class is instantiated. */
template<bool B>struct bc{};
template<class F>struct W{};
template<class P>using A=bc<requires(P p){[](P a){return a;}(p);}>;
template<class P,class Q>using B=bc<requires(P p,Q q){[](auto a,Q){return a;}(p,q);}>;
template<class P>using D=W<decltype([](P a){return a;}(P()))>;
template<class T>void f(T,A<T>){}
template<class T>void g(T,bc<requires(T p){[](T a){return a;}(p);}>){}
template<class T>void d(T,D<T>){}
namespace N{template<class T>void h(T,A<T>){}}
template<class T>struct O{
  template<class U>static void f(U,B<U,U>){}
  template<class U>static void g(U,B<T,U>,B<U,T>){}
  template<class U>static void h(U,B<T,T>,D<T>){}
  template<class U>static void d(U,D<U>,D<U>){}
  template<class U>static void w(U,decltype([](U){return 1;}(U()))){}
};
void use(){
  f(1,bc<true>());g(1,bc<true>());d(1,W<int>());N::h(1,bc<true>());
  O<char>::f(1,bc<true>());O<char>::g(1,bc<true>(),bc<true>());O<char>::h(1,bc<true>(),W<char>());
  O<char>::d(1,W<int>(),W<int>());O<char>::w(1,1);
}
// MANGLE: _Z1dIiEvT_1WIDTclL3$_2EcvS0__EEEE
// MANGLE: _Z1fIiEvT_2bcIXrQS0__XclL3$_0EfL0p_EEEE
// MANGLE: _Z1gIiEvT_2bcIXrQS0__XclL3$_1Efp_EEEE
// MANGLE: _ZN1N1hIiEEvT_2bcIXrQS1__XclLNS_3$_3EEfL0p_EEEE
// MANGLE: _ZN1OIcE1dIiEEvT_1WIDTclLNS0_UlS2_E_EEcvS2__EEEES3_IDTclLNS0_UlS2_E0_EEcvS2__EEEE
// MANGLE: _ZN1OIcE1fIiEEvT_2bcIXrQS2_S2__XclLNS0_UlS2_S2_E_EEfL0p_fL0p0_EEEE
// MANGLE: _ZN1OIcE1gIiEEvT_2bcIXrQcS2__XclLNS0_UlS2_S2_E_EEfL0p_fL0p0_EEEES3_IXrQS2_c_XclLNS0_UlS2_cE_EEfL0p_fL0p0_EEEE
// MANGLE: _ZN1OIcE1hIiEEvT_2bcILb1EE1WIcE
// MANGLE: _ZN1OIcE1wIiEEvT_DTclLNS0_UlS2_E1_EEcvS2__EEE
