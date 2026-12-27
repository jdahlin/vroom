//% flags -std=c++20
/* [enum.udecl]/2: a using-enum-declaration declares the enumerators of the
   enumeration it names, none of the names written in it: one that is
   ill-formed leaves the alias template and the class template of its
   simple-template-id as they are, so each later error through them is
   reported where it is */
/* diag-differs: clang says "'A<int>' (aka 'int') is not an enumerated type" and "'W<int>' is not an enumerated type" */
enum class E { a };
template <class T> using A = T;
template <class T> struct W {};
using enum A<int>;
using enum A<float>;
using enum W<int>;
using enum W<long>;
using enum A<E>;
A<int> still_an_alias;
W<int> still_a_class;
static_assert(a == E::a);
