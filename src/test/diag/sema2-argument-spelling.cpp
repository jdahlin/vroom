/* diag-vxx-flags: -ferror-limit=0 -std=c++20  -fsyntax-only */
/* [impl.clang]: template arguments in a class type's name */
enum E { e, e2 }; enum class F : char { f = 3 }; namespace N { enum G { g }; int v; struct S { int m; }; }
template <int N::S::*...> struct RR {}; template <const char (*)[3]> struct SA {};
template <class T> struct Show; template <char C> struct A {}; template <short S> struct B {}; template <auto V> struct D {}; template <E> struct H {}; template <F> struct I {}; template <N::G> struct J {}; template <auto... V> struct K {}; template <int *> struct L {}; template <int &> struct M {}; template <bool, wchar_t, char16_t> struct O {}; template <class T, T V> struct Q {}; template <int N::S::*> struct R {}; template <N::S> struct U {};
template <template <class> class> struct W {}; template <double> struct X {}; template <unsigned long, unsigned char> struct Y {};
int x01 = Show<A<'a'>>();
int x02 = Show<A<1>>();
int x03 = Show<B<1>>();
int x04 = Show<D<(short)1>>();
int x05 = Show<D<'c'>>();
int x06 = Show<D<1u>>();
int x07 = Show<H<e2>>();
int x08 = Show<H<(E)5>>();
int x09 = Show<I<F::f>>();
int x10 = Show<I<(F)9>>();
int x11 = Show<J<N::g>>();
int x12 = Show<K<1, 2l, 'x', true>>();
int x13 = Show<L<&N::v>>();
int x14 = Show<L<nullptr>>();
int x15 = Show<M<N::v>>();
int x16 = Show<O<true, L'a', u'\n'>>();
int x17 = Show<Q<long, 3>>();
int x18 = Show<R<&N::S::m>>();
int x19 = Show<U<N::S{3}>>();
int x20 = Show<X<1.5>>();
int x21 = Show<Y<3, 200>>();
int x22 = Show<D<e>>();
int x23 = Show<D<&N::v>>();
int x24 = Show<D<F::f>>();
int x25 = Show<D<nullptr>>();
int x26 = Show<D<2.0>>();
int x27 = Show<Q<char, '\''>>();
