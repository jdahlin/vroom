/* [abi:mangle.unresolved-name] [impl.clang]: the class template a function is
   a member of is written in its signature without arguments, as the
   injected-class-name is; another class with them.  The decltype of a variable
   template-id is Dt. */
template<class U>struct O{template<class T>static int s(T){return 0;} template<class T>static constexpr T v=1; static int p(int){return 1;}
template<class V>struct I{static int s2(int){return 0;} template<class T>auto a(T t)->decltype(O::s<T>(t)){return 0;}template<class T>auto b(T t)->decltype(O<U>::I<V>::s2(t)){return 0;} template<class T>auto c(T t)->decltype(I::s2(t)){return 0;} 
template<class T>auto d(T t)->decltype(O<V>::s(t)){return 0;} };
};
template<class T>auto f(T t)->decltype(O<int>::s<T>(t)){return 0;} template<class T>auto f2(T t)->decltype(O<int>::v<T>){return 0;} namespace N{template<class T>T v=1;} template<class T>auto f3(T t)->decltype(N::v<T>){return 0;}
template<class U>struct D:O<U>{template<class T>auto a(T t)->decltype(O<U>::s(t)){return 0;} template<class T>auto b(T t)->decltype(D::s(t)){return 0;}};
template<class U>struct O2{template<class T>static int s(T){return 0;} template<class T>auto a(T t)->decltype(O2::s(t));}; template<class U>template<class T>auto O2<U>::a(T t)->decltype(O2::s(t)){return 0;}
template<>struct O2<char>{template<class T>static int s(T){return 0;} template<class T>auto a(T t)->decltype(O2::s(t)){return 0;} template<class T>auto b(T t)->decltype(O2<char>::s(t)){return 0;}};
template<class U>struct O2<U*>{template<class T>static int s(T){return 0;} template<class T>auto a(T t)->decltype(O2::s(t)){return 0;} template<class T>auto b(T t)->decltype(O2<U*>::s(t)){return 0;}};
int main(){O<int>::I<long>i;i.a(1);i.b(1);i.c(1);i.d(1);f(1);f2(1);f3(1);D<int>().a(1);D<int>().b(1);O2<int>().a(1);O2<char>().a(1);O2<char>().b(1);O2<int*>().a(1);O2<int*>().b(1);}
// MANGLE: _Z1fIiEDTclsr1OIiEE1sIT_Efp_EES0_
// MANGLE: _Z2f2IiEDtsr1OIiEE1vIT_EES0_
// MANGLE: _Z2f3IiEDtsr1NE1vIT_EES0_
// MANGLE: _ZN1DIiE1aIiEEDTclsr1OIiEE1sfp_EET_
// MANGLE: _ZN1DIiE1bIiEEDTclsr1DE1sfp_EET_
// MANGLE: _ZN1OIiE1IIlE1aIiEEDTclsr1OIiEE1sIT_Efp_EES4_
// MANGLE: _ZN1OIiE1IIlE1bIiEEDTclL_ZNS2_2s2EiEfp_EET_
// MANGLE: _ZN1OIiE1IIlE1cIiEEDTclL_ZNS2_2s2EiEfp_EET_
// MANGLE: _ZN1OIiE1IIlE1dIiEEDTclsr1OIlEE1sfp_EET_
// MANGLE: _ZN2O2IcE1aIiEEDTclsr2O2E1sfp_EET_
// MANGLE: _ZN2O2IcE1bIiEEDTclsr2O2E1sfp_EET_
// MANGLE: _ZN2O2IiE1aIiEEDTclsr2O2E1sfp_EET_
// MANGLE: _ZN2O2IPiE1aIiEEDTclsr2O2E1sfp_EET_
// MANGLE: _ZN2O2IPiE1bIiEEDTclsr2O2E1sfp_EET_
