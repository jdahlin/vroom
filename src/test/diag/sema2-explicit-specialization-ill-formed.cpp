/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [temp.expl.spec]/7: an explicit specialization after an explicit
   instantiation declaration; [basic.def.odr]/1: two definitions of one
   explicit specialization; /3: declared in a namespace not enclosing
   its template's */
template <class T> int f(T) { return 1; }
extern template int f(int);
template <> int f(int) { return 2; }

template <class T> int h(T) { return 1; }
template <> int h(long) { return 2; }
template <> int h(long) { return 3; }

template <class T> struct A {};
template <> struct A<int> {};
template <> struct A<int> {};

template <class T> struct B {};
template <class T> int k(T) { return 1; }
namespace X {
template <> struct B<int> {};
template <> int k(int) { return 2; }
} // namespace X

template <class T> struct C {};
C<int> object;
template <> struct C<int> {};
