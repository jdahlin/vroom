/* [temp.class.spec.match]/2: a partial specialization whose pattern L<T1> names a
   template template parameter and whose enable_if argument names none matches by
   substitution (Boost.Mp11's mp_take_c_impl) */
template<bool B, class T = void> struct enable_if {};
template<class T> struct enable_if<true, T> { using type = T; };
template<class... T> struct list {};
template<unsigned long N, class L, class = void> struct a;
template<unsigned long N, template<class...> class L, class T1>
struct a<N, L<T1>, typename enable_if<N >= 1>::type> { using type = int; };
static_assert(__is_same(a<5, list<char>>::type, int));
template<unsigned long N, class L, class = void> struct b;
template<unsigned long N, template<class...> class L, class T1, class... T>
struct b<N, L<T1, T...>, typename enable_if<N >= 1>::type> { using type = int; };
static_assert(__is_same(b<5, list<char>>::type, int));

template<unsigned long N, class L, class = void> struct c;
template<template<class...> class L, class T1>
struct c<1, L<T1>> { using type = int; };
template<template<class...> class L, class T1, class... T, unsigned long N>
struct c<N, L<T1, T...>, typename enable_if<(N >= 2)>::type> { using type = char; };
static_assert(__is_same(c<1, list<char>>::type, int));
static_assert(__is_same(c<2, list<char, int>>::type, char));
int main()
{
    return 0;
}
