/* [temp.deduct]/8: a template template argument given more template arguments than
   it has parameters fails the substitution (Boost.Mp11's mp_valid), no error */
struct yes {}; struct no {};
template<template<class...> class F, class... T> struct valid_impl
{
    template<template<class...> class G, class = G<T...>> static yes check(int);
    template<template<class...> class> static no check(...);
    using type = decltype(check<F>(0));
};
template<template<class...> class F, class... T> using valid = typename valid_impl<F, T...>::type;
template<class T> struct one {};
static_assert(__is_same(valid<one, int>, yes));
static_assert(__is_same(valid<one, int, int>, no));
static_assert(__is_same(valid<one>, no));

int main()
{
    return 0;
}
