/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [temp.pre]/2, [temp.mem.enum]/1: a head too many of an enumeration */
template <class T> struct A { template <class U> struct B { enum E : int; }; };
template <class T> template <class U> enum N : int { n };
template <class T> template <class U> template <class V> enum A<T>::B<U>::E : int { e };
template <class T> struct G { enum F : int; };
template <class T> template <class U> enum G<T>::F : int { f };
namespace N1 { enum K : int; }
template <class T> enum N1::K : int { k };
