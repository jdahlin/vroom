/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [diff.cpp14.except]/1: the types of a removed dynamic exception
   specification are instantiated where it is needed */
template <class T> struct C { C() throw(typename T::type); };
struct D : C<void> {};
struct E : C<int> {};
E e;
