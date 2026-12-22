/* cxx-run-flags: -std=c++20 -fsema2 */
/* Template template-arguments whose templates have other parameters or
   constraints than the parameter: the mangled names say so. */
template<class T> concept A = true;
template<class T> concept C = A<T> && true;
template <class> struct K {}; template<A> struct KA {}; template<class,class=int> struct K2 {}; template<class...> struct KV {}; template<C> struct KC{};
template <int> struct I {}; template <auto> struct U {};
template<template<class> class P, class T> void one(P<T>) {}
template<template<class...> class P, class... T> void many(P<T...>) {}
template<template<A> class P, class T> void con(P<T>) {}
template<template<C> class P, class T> void cc(P<T>) {}
template<template<auto> class P> void au(P<1>) {}
template<template<int> class P> void in(P<1>) {}
template<template<class> requires true class P> void rq(P<int>) {}
template<template<class> class... P> void pk(P<int>...) {}
template<template<class> class P> struct S {};
void g(S<KA>) {}
int main()
{
    one(K<int>()); one(KA<int>()); many(K<int>()); many(KA<int>()); many(K2<int>()); many(KV<int>()); con(K<int>()); con(KA<int>()); cc(KA<int>()); cc(KC<int>()); one(K2<int>());one(KV<int>()); au(I<1>()); au(U<1>()); in(U<1>()); pk(KA<int>(),K<int>());
}
