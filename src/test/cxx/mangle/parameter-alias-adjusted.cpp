/* [dcl.fct]/5: a parameter named by an alias template keeps the alias in the
   symbol only when its type is not adjusted: an array and a function are the
   pointer, a const type has no const [impl.clang].  And <=> is ss. */
struct A{int operator*=(A);int operator<=>(A);};
template<class T>auto f(T*t)->decltype(*t*=*t){return 0;} template<class T>auto g(T*t)->decltype(*t<=>*t){return 0;}
template int f(A*); template int g(A*);
template<class T>using X=T; template<class T,class U>using Y=U;
template<class T>using X3=int[3]; template<class T>using XF=void(int); template<class T>using XK=const int;
template<class T>void p1(T,X3<T>){} template<class T>void p2(T,XF<T>){} template<class T>void p3(T,XK<T>){}
template<class T>void p4(T,X<const T>){} template<class T>void p5(T,Y<T,int[3]>){} template<class T>void p6(T,Y<T,T[3]>){} template<class T>void p7(T,const X3<T>){}
void use(){p1(1,0);p2(1,0);p3(1,0);p4(1,0);p5(1,0);p7(1,0);}
// MANGLE: _Z1fI1AEDTmLdefp_defp_EPT_
// MANGLE: _Z1gI1AEDTssdefp_defp_EPT_
// MANGLE: _Z2p1IiEvT_Pi
// MANGLE: _Z2p2IiEvT_PFviE
// MANGLE: _Z2p3IiEvT_i
// MANGLE: _Z2p4IiEvT_S0_
// MANGLE: _Z2p5IiEvT_Pi
// MANGLE: _Z2p7IiEvT_PKi
