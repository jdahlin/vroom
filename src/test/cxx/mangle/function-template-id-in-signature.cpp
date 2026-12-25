/* [abi:mangle.unresolved-name] [impl.clang]: a template-id of function
   templates in a signature, with and without &. */
template<class T>int s(T){return 0;} namespace N{template<class T>int s(T){return 0;} template<class T>int s(T,int){return 0;}struct Q{template<class T>static int m(T){return 1;}template<class T>int nm(T){return 1;}};} 
template<int(*)(int)>struct W{}; template<class T>void a(W<&N::s<T>>*){} template<class T>void b(W<N::s<T>>*){} template<class T>void c(W<&::s<T>>*){} template<class T>void d(W<&N::Q::m<T>>*){} 
template<class T>auto e(T t)->decltype(N::s<T>(t)){return 0;} template<class T>auto f(T t)->decltype((*&N::Q::m<T>)(t)){return 0;}
template<class T>auto g(T t)->decltype((N::Q().*&N::Q::nm<T>)(t)){return 0;}
template<class U>struct O{template<class T>static int s(T){return 0;} template<class T>void h(W<&s<T>>*){} template<class T>void i(W<&O::s<T>>*){} template<class T>void j(W<&::s<U>>*,T){}};
template<int(N::Q::*)(int)>struct M{}; template<class T>void k(M<&N::Q::nm<T>>*){}
template<class T>T operator+(T a,W<&s<T>>*); 
void u(){a<int>(0);b<int>(0);c<int>(0);d<int>(0);e(1);f(1);g(1);O<int>().h<int>(0);O<int>().i<int>(0);O<int>().j(0,1);k<int>(0);}
// MANGLE: _Z1aIiEvP1WIXadsr1NE1sIT_EEE
// MANGLE: _Z1bIiEvP1WIXsr1NE1sIT_EEE
// MANGLE: _Z1cIiEvP1WIXadgs1sIT_EEE
// MANGLE: _Z1dIiEvP1WIXadsr1N1QE1mIT_EEE
// MANGLE: _Z1eIiEDTclsr1NE1sIT_Efp_EES0_
// MANGLE: _Z1fIiEDTcldeadsr1N1QE1mIT_Efp_EES0_
// MANGLE: _Z1gIiEDTcldscvN1N1QE_Eadsr1N1QE2nmIT_Efp_EES2_
// MANGLE: _Z1kIiEvP1MIXadsr1N1QE2nmIT_EEE
// MANGLE: _ZN1OIiE1hIiEEvP1WIXad1sIT_EEE
// MANGLE: _ZN1OIiE1iIiEEvP1WIXadsr1OE1sIT_EEE
// MANGLE: _ZN1OIiE1jIiEEvP1WIXadL_Z1sIiEiT_EEES4_
