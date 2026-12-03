/* [temp.arg.nontype]/2, [conv.prom]/4: an enumeration-typed parameter as
   an integral parameter's argument: an alias's type and a deduction with
   the enumerator explicit */
typedef unsigned long uptr;
template <uptr N, typename P> struct M { using PointerT = P; };
enum K { A, B };
template <typename T, typename U> struct same { static const bool value = false; };
template <typename T> struct same<T, T> { static const bool value = true; };
template <typename TagT> struct H {
  template <TagT N> using X = M<N, char *>;
  template <TagT N, typename P> static P f(M<N, P> *);
};
static_assert(same<H<K>::X<B>, M<1, char *>>::value, "alias");
M<1, char *> *mp;
static_assert(same<decltype(H<K>::f<B>(mp)), char *>::value, "deduce");
int main() { return 0; }
