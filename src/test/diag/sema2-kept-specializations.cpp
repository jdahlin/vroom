/* diag-vxx-flags: -ferror-limit=0 -std=c++20  -fsyntax-only */
struct A {
  template<typename T> struct C;
  template<typename T> void f();
  template<typename T> static int N;
  struct B {
    template<> struct C<float>;
    template<> void f<float>();
    template<> int N<float>;
    template<typename T> struct C<T**>;
    template<typename T> static int N<T**>;
    template<> struct A::C<double>;
    template<> void A::f<double>();
    template<> int A::N<double>;
    template<typename T> struct A::C<T***>;
    template<typename T> static int A::N<T***>;
  };
  template <class> struct E { template <class> struct F {}; };
  template <> template <class> struct E<void>::F {};
  template <> template <class> struct E<char>::F {};
  template <> template <class> struct E<char>::F {};
};
template<typename T> struct A::C<T****>;
template<typename T> int A::N<T****>;
namespace C {
  template<typename T> struct A::C<T*****>;
  template<typename T> int A::N<T*****>;
}
template<typename> struct F { template<typename> struct F2 { template<> void f<void>() {} }; };
struct s { consteval ~s() {} };
constexpr int *p = 0;
constexpr int *q2 = &p[0];
constexpr int *q3 = &*(p+0);
constexpr int *q4 = &p[1];
struct Y { int a, b; };
constexpr Y *y = 0;
constexpr int *q5 = &y[0].b;
constexpr int *q6 = &y->a;
template<int> struct Constant { template<int> static const int u = 1; template<> const int u<0> = 2; };
template<> template<int> constexpr int Constant<0>::u = 3;
template<> template<> constexpr int Constant<0>::u<0> = 4;
static_assert(Constant<1>().u<1> == 1);
static_assert(Constant<1>().u<0> == 2);
static_assert(Constant<0>().u<1> == 3);
template <typename T, typename U> struct Collision {
    template <typename> static int v1;
    template <> int v1<T>;
    template <> int v1<U>;
    template <typename> struct S2;
    template <> struct S2<T> {};
    template <> struct S2<U> {};
};
Collision<int, int> collision;
struct Constrained {
    template <typename> void f() requires true;
    template <> void f<int>() requires true;
};
template<class T> void h();
template<> static void h<int>();
template<> static void h<char>() {}
template<> extern void h<long>();
template<> extern void h<short>() {}
struct Storage{ template<class T> static int x; template<class T> static void g(); };
template<> extern int Storage::x<int>;
template<> extern int Storage::x<char> = 1;
template<> extern void Storage::g<char>();
template<class T> extern int Storage::x<T*>;
template<class T> extern int Storage::x;
template<class T> extern void Storage::g(){}
template<class T> struct Generic { static int x; static void g(); };
template<> extern int Generic<int>::x;
template<> extern int Generic<char>::x=1;
template<> extern void Generic<int>::g();template<class T> extern void Generic<T>::g(){}
template<class T> extern int Generic<T>::x;
