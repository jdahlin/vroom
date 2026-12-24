/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [temp.explicit]/5: an explicit instantiation definition of what has no
   definition */
template<class T> void f1(T);
template void f1(int);
extern template void f1(long);
template<class T> struct S { void m(); static int s; struct N; enum class E; template<class U> void t(U); };
template void S<int>::m();
template int S<int>::s;
template struct S<int>::N;
template void S<int>::t(int);
extern template void S<long>::m();
template<class T> struct U;
template struct U<int>;
template<class T> void f1(T) {}
template<class T> T v;
template int v<int>;
template<class T> void f2(T);
template void f2(int);
template<> void f2(char);
template void f2(char);
