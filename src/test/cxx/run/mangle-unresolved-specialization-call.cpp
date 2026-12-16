/* a call with dependent arguments in a trailing return type names its
   specialization as written (harfbuzz HB_PARTIALIZE) */
template <unsigned P, class A, class B> int part(A a, B b) { return P + b; }
struct S {
  template <class T> auto operator()(T &&v) const -> decltype(part<2>(+this, static_cast<T &&>(v))) { return part<2>(+this, static_cast<T &&>(v)); }
};
int main() { S s; return s(1) != 3; }
