// [temp.class.spec]/1, [temp.class.order]: two partial specializations that
// each have a pack expansion the other lacks (L<Cs...>, D, D and L<>, D, D,
// Ts...) are unordered, not one declared twice: the template stays usable
// and a more specialized third one decides (WebKit's brigand::split).
template<class L, class C, typename D, typename... Ts> struct split;
template<template<typename...> class L, typename... Os, typename... Cs, typename D, typename T, typename... Ts>
struct split<L<Os...>, L<Cs...>, D, T, Ts...> { static constexpr int v = 1; };
template<template<typename...> class L, typename... Os, typename... Cs, typename D, typename T>
struct split<L<Os...>, L<Cs...>, D, T> { static constexpr int v = 2; };
template<template<typename...> class L, typename... Os, typename... Cs, typename D, typename... Ts>
struct split<L<Os...>, L<Cs...>, D, D, Ts...> { static constexpr int v = 3; };
template<template<typename...> class L, typename... Os, typename... Cs, typename D>
struct split<L<Os...>, L<Cs...>, D, D> { static constexpr int v = 4; };
template<template<typename...> class L, typename... Os, typename D, typename... Ts>
struct split<L<Os...>, L<>, D, D, Ts...> { static constexpr int v = 5; };
template<template<typename...> class L, typename... Os, typename D>
struct split<L<Os...>, L<>, D, D> { static constexpr int v = 6; };
template<class...> struct li;
static_assert(split<li<>, li<int>, char, int, int>::v == 1);
static_assert(split<li<>, li<int>, char, int>::v == 2);
static_assert(split<li<>, li<int>, char, char, int>::v == 3);
static_assert(split<li<>, li<int>, char, char>::v == 4);
static_assert(split<li<>, li<>, char, char, int>::v == 5);
static_assert(split<li<>, li<>, char, char>::v == 6);
int main() { return 0; }
