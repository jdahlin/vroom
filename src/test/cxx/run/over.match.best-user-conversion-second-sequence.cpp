/* [over.match.best]/2.2, [over.match.copy]/1.2: copy-initializing OpIndex
   from a class with operator OpIndex() and operator OptionalOpIndex() (a
   class derived from OpIndex) picks the first, whose second standard
   conversion is the identity (V8's turboshaft Var in a braced list of
   OpIndex, wasm-wrappers.h) */
struct OpIndex { int id; };
struct OptionalOpIndex : protected OpIndex { int oid; };
template <class T> struct V : OpIndex {};
template <class T> struct OptionalV : OptionalOpIndex {};
template <class T> struct ConstOrV { int c; };
template <class T> constexpr bool cov_exists = sizeof(T) > 0;
template <class T> struct tr { template <class U> struct icf { static constexpr bool value = true; }; };
template <class T> struct Var {
  int v;
  explicit Var(int v) : v(v) {}
  template <class U> operator V<U>() const requires tr<U>::template icf<T>::value { return V<U>{{v}}; }
  template <class U> operator OptionalV<U>() const requires tr<U>::template icf<T>::value { return {}; }
  template <class U> operator ConstOrV<U>() const requires(cov_exists<U> && tr<U>::template icf<T>::value) { return {v}; }
  operator OpIndex() const { return {v}; }
  operator OptionalOpIndex() const { OptionalOpIndex o; o.oid = 9; return o; }
};
template <class T> struct SV : Var<T> { using Var<T>::Var; };
int main() {
  SV<int> x(4);
  OpIndex o = x;
  if (o.id != 4) return 1;
  OpIndex arr[2] = {OpIndex{1}, x};
  if (arr[0].id + arr[1].id != 5) return 2;
  return 0;
}
