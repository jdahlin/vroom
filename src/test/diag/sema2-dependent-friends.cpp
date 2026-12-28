/* diag-vxx-flags: -ferror-limit=0 -std=c++20  -fsyntax-only */
struct X { template <class U> struct C {}; template <class U> void f(U); void g(); };
struct E1 { template <class U> friend struct X::C<U>; };
struct E2 { template <class T> template <class U> friend struct X::C; };
struct E3 { template <class T> template <class U> friend void X::f(U); };
struct E4 { template <class T> template <class U> void h(U); };
struct E5 { template <class T> template <class U> struct Y; };
struct E6 { template <class T> template <class U> friend struct Z; };
struct E7 { template <class T> template <class U> void h(U) {} };
struct E8 { template <class T> template <class U> using V = U; };
struct E9 { template <class T> template <class U> static int s; };
struct E10 { template <class T> template <class U> friend void ff(U); };
struct E11 { template <class T> friend struct T::Q; };
struct E12 { template <class T> friend struct X::C<long>; };
namespace cwg5 { template <class T> struct T1 {}; struct F { template <class U> friend T1<U>; template <class U> friend class T1<U>; }; }
template <class T> struct A { template <class U> struct C { struct E {}; }; template <class U> static void h(U); A(); ~A(); operator int(); };
struct D4 {
  template <class T> template <class U> friend void A<T>::h(U);
private: static int n;
};
struct D5 {
  template <class T> template <class U> friend struct A<T>::C;
private: static int n;
};
struct D6 {
  template <class T> template <class U> friend struct A<T>::template C<U>::E;
private: static int n;
};
struct D7 {
  template <class T> friend A<T>::A();
  template <class T> friend A<T>::~A();
  template <class T> friend A<T>::operator int();
private: static int n;
};
struct D8 {
  template <class T> friend struct A<T>::template C<long>;
private: static int n;
};
struct D9 {
  template <class T> friend void A<T>::template h<long>(long);
private: static int n;
};
struct D10 {
  template <class T> friend int A<T>::n;
  template <class T> template<class U> friend int A<T>::m;
private: static int n;
};
int a4 = D4::n;
int a5 = D5::n;
int a6 = D6::n;
int a7 = D7::n;
int a10 = D10::n;
template <class T> concept K = true;
template <class T> struct R {
  struct M { template <class U> friend void f2() requires K<U> {} };
  struct C1 { template <class U> friend void f3() {} };
  struct C2 { friend void f4() {} };
  template<class> struct C3 { friend void f5() {} };
};
R<int>::M a; R<float>::M b;
R<int>::C1 a1; R<float>::C1 b1;
R<int>::C2 a2; R<float>::C2 b2;
R<int>::C3<int> a3; R<float>::C3<int> b3;
template <class T> struct N {
  friend void foo() requires true {}
  friend void foo() requires true {}
};
N<int> n;
template <class T> struct N2 {
  friend void foo2() {}
  friend void foo2() {}
};
N2<int> n2;
template <class T> struct N3 {
  friend void foo3(T) {}
  friend void foo3(T) {}
};
N3<int> n3;
