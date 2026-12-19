//% flags -std=c++20
/* [enum.udecl]/1 (CWG2621): the type a using-enum-declaration names through a
   simple-template-id shall be an enumeration; an incomplete one has no
   reachable enum-specifier */
/* diag-differs: clang words them "'A<int>' (aka 'int') is not an enumerated type" and "enumeration 'Opaque' is incomplete" */
enum class Opaque : int;
template <class T> using A = T;
template <class T> using B = T;
template <class T> struct W {};
using enum A<int>;
using enum W<int>;
using enum B<Opaque>;
