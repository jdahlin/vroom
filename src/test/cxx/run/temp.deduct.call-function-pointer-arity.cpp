// [temp.deduct.call]/4, [temp.over]/1: a template R (*)() deduces nothing
// from a pointer to a function of one parameter (a specialization of a
// static member template): the candidate is dropped and R (*)(A1)'s is
// chosen (clang's Marshallers.h makeMatcherAutoMarshall overloads).
template <class T> struct M {};
template <template <class, class> class AT, class T, class To> struct Ad {};
template <class A, class B> struct V {};
template <class...> struct TL;
template <class H, class... R> struct TL<H, R...> { using head = H; using tail = TL<R...>; };
template <template <class, class> class AT, class From, class To> struct F {
  template <typename T> static Ad<AT, T, To> create(const M<T> &) { return {}; }
};
template <class R> int mk(R (*)()) { return 0; }
template <class R, class A1> int mk(R (*)(A1)) { return 1; }
template <class A, class B> int mk(V<A, B>) { return 2; }
template <class A, class B> struct Has {};
template <template <class, class> class AT, class From, class To> struct C {
  using Fn = F<AT, From, To>;
  int out = 0;
  template <class TL> void collect(TL);
};
template <template <class, class> class AT, class From, class To>
template <class TL>
inline void C<AT, From, To>::collect(TL) {
  out += mk(&Fn::template create<typename TL::head>);
}
int main() { C<Has, TL<int>, TL<int>> c; c.collect(TL<int, char>()); return c.out == 1 ? 0 : 1; }
