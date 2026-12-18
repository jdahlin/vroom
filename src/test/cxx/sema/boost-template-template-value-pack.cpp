// Boost mp11/detail/mp_is_value_list: template<template<auto...> class L, auto... A>
// matches only the value lists, a partial specialization over a template
// template-parameter with a non-type pack ([temp.deduct.type]/8).
// EXPECT: pass
template<class...> struct tl {};
template<auto...> struct vl {};
template<class T> struct is_vl { static const bool value = false; };
template<template<auto...> class L, auto... A> struct is_vl<L<A...>> { static const bool value = true; };
static_assert(!is_vl<tl<int, char>>::value, "type list is not a value list");
static_assert(is_vl<vl<1, 2>>::value, "");
static_assert(!is_vl<tl<>>::value, "");
static_assert(is_vl<vl<>>::value, "");
int main() {}
