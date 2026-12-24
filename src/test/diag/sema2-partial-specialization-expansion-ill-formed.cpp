/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [temp.deduct.type]/9: a template argument list with an expansion that is not the last argument is a non-deduced context */
template <class A> struct Z {};
template <class T, class... U> struct Z<U..., T> {};
template <class... T> struct X;
template <class A> struct Y {};
template <class... T, class U> struct Y<X<T..., U>> {};
template <class U, class... T> struct Y<X<U, T...>> {};
template <class A, class... B> struct W {};
template <class T, class... U> struct W<T, U..., T> {};
template <class T> struct W<int> {};
template <class T> struct W<typename T::x> {};
template <class T> struct Q {};
template <class... U, class T> struct Q<int(U..., T)> {};
template <class T, class... U> struct Q<long(T, U...)> {};
