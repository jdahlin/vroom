/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [temp.class.spec] partial specializations that are ill-formed
   (as clang: the redefinition's template-id is printed canonically) */
template <class T, class U> struct A {};
template <class T, class U> struct A<T, U> {};
template <class T, class U> struct A<T, int> {};
template <class T> struct B {};
template <class T> struct B<int> {};
template <class T> struct C {};
template <class T> struct C<T *> {};
template <class U> struct C<U *> {};
