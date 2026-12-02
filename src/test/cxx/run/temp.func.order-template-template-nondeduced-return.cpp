/* [temp.func.order], [temp.deduct.partial]/3.3, [temp.deduct.type]/5.1: an
   explicit instantiation naming one of two member templates with a
   template template parameter, whose return type HT<String>::MaybeType is a
   non-deduced context: the more specialized is chosen (V8's
   FactoryBase<Factory>::NewConsString) */
struct String {};
template <class T> struct MH { int v; };
template <class T> struct H { int v; using MaybeType = MH<T>; };
template <class T> struct I { int v; using MaybeType = MH<T>; };
template <class A, class B> constexpr bool conv = true;
template <class Impl> struct F {
  template <template <class> class HT>
  typename HT<String>::MaybeType cons(HT<String> l, HT<String> r, int a = 0);
  template <template <class> class HT, class L, class R>
  typename HT<String>::MaybeType cons(HT<L> l, HT<R> r, int a = 0) { return cons(HT<String>{l.v}, HT<String>{r.v}, a + 100); }
};
template <class Impl>
template <template <class> class HT>
typename HT<String>::MaybeType F<Impl>::cons(HT<String> l, HT<String> r, int a) { return {l.v + r.v + a}; }
struct Fa {};
template MH<String> F<Fa>::cons(H<String>, H<String>, int);
template MH<String> F<Fa>::cons(I<String>, I<String>, int);
struct X {};
int main() {
  F<Fa> f;
  if (f.cons(H<String>{1}, H<String>{2}).v != 3) return 1;
  if (f.cons(H<X>{1}, H<String>{2}).v != 103) return 2;
  return 0;
}
