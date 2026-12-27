/* [temp.expl.spec]/16: a member template of a class template specialized for
   one of its implicit specializations, and the specialization's members
   defined outside it */
int wrong = 0;
template<typename T> struct A { template<typename U> struct B; };
template<> template<typename U> struct A<int>::B { void f(); void g(); template<typename V> void h(); static int s; struct N; enum class E; };
template<> template<typename U> void A<int>::B<U>::f() {}
template<> template<typename U> template<typename V> void A<int>::B<U>::h() {}
template<> template<typename U> int A<int>::B<U>::s = 3;
template<> template<typename U> struct A<int>::B<U>::N { int m = 4; };
template<> template<typename U> enum class A<int>::B<U>::E { e = 5 };
template<> template<> void A<int>::B<char>::f() { wrong = 1; }
int main() { A<int>::B<int> b; b.f(); b.h<int>(); A<int>::B<int>::N n; return A<int>::B<int>::s + n.m + (int)A<int>::B<int>::E::e - 12 + wrong; }
