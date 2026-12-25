/* [abi:mangle.unresolved-name] [impl.clang]: the class template a function is
   a member of is written in its signature without arguments, as the
   injected-class-name is; another class with them.  The decltype of a variable
   template-id is Dt. */
template<int(*)(int)>struct W{};
template<class U>struct O{template<class T>static int s(T){return 0;} template<class T>static constexpr T v=1;
template<class T>void i(W<&O::s<T>>*){} template<class T>void i2(W<&O<U>::s<T>>*){} 
template<class T>auto j(T t)->decltype(O::s<T>(t)){return 0;} template<class T>auto j2(T t)->decltype(O<U>::s<T>(t)){return 0;} template<class T>auto j3(T t)->decltype(O::s(t)){return 0;} template<class T>auto k(T t)->decltype(O::v<T>){return 0;} template<class T>auto k2(T t)->decltype(O<U>::template v<T>){return 0;}};
struct P{template<class T>static int s(T){return 0;}template<class T>void i(W<&P::s<T>>*){} };
void u(){O<int>().i<int>(0);O<int>().i2<int>(0);O<int>().j(1);O<int>().j2(1);O<int>().j3(1);O<int>().k(1);O<int>().k2(1);P().i<int>(0);}
// MANGLE: _ZN1OIiE1iIiEEvP1WIXadsr1OE1sIT_EEE
// MANGLE: _ZN1OIiE1jIiEEDTclsr1OE1sIT_Efp_EES2_
// MANGLE: _ZN1OIiE1kIiEEDtsr1OE1vIT_EES2_
// MANGLE: _ZN1OIiE2i2IiEEvP1WIXadsr1OE1sIT_EEE
// MANGLE: _ZN1OIiE2j2IiEEDTclsr1OE1sIT_Efp_EES2_
// MANGLE: _ZN1OIiE2j3IiEEDTclsr1OE1sfp_EET_
// MANGLE: _ZN1OIiE2k2IiEEDtsr1OE1vIT_EES2_
// MANGLE: _ZN1P1iIiEEvP1WIXadsr1PE1sIT_EEE
