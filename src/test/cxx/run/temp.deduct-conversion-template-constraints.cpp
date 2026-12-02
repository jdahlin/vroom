// [temp.deduct]/5: a conversion function template whose constraints the
// deduced arguments do not satisfy is no candidate (V8 turboshaft
// Var<T>::operator V<U>() requires v_traits<U>::implicitly_constructible_from<T>,
// LoadField(V<Object>) beside LoadField(V<WordPtr>))
extern "C" int printf(const char *, ...);
template <class T, class U> struct is_same { static constexpr bool value = false; };
template <class T> struct is_same<T, T> { static constexpr bool value = true; };
struct Object {}; struct String : Object {}; struct WordPtr {}; struct Any {};
template <class T> struct v_traits {
  template <class U> struct implicitly_constructible_from {
    static constexpr bool value = is_same<T, U>::value || is_same<T, Object>::value;
  };
};
struct OpIndex { int id; };
template <class T> struct V : OpIndex { V(int i = 0) : OpIndex{i} {} };
template <class T> struct Var {
  int v = 7;
  template <class U> operator V<U>() const
    requires v_traits<U>::template implicitly_constructible_from<T>::value
  { return V<U>(v); }
  operator OpIndex() const { return OpIndex{v}; }
};
template <class T> struct ScopedVar : Var<T> { };
struct FieldAccess { int off; };
struct A {
  template <class Rep = Any> int LoadField(V<Object> o, const FieldAccess &a) { return o.id * 100 + 1; }
  template <class Rep = Any> int LoadField(V<WordPtr> o, const FieldAccess &a) { return o.id * 100 + 2; }
};
int main() { A a; ScopedVar<String> r; printf("%d\n", a.LoadField(r, FieldAccess{1})); }
