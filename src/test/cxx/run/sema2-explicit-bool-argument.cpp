/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.arg.explicit], [temp.dep.candidate]: a member called with `<true>` and
// dependent arguments, beside a member template of the same name that takes a
// type: the call is made at instantiation (the standard library's
// basic_string::_M_construct)
template <class C> struct S {
  using size_type = unsigned long;
  template <class I> void con(I, I, int) { n = 100; }
  void con(size_type, C) { n = 101; }
  template <bool B> void con(const C *p, size_type k);
  S(const S &s) { con<true>(s.data(), s.len()); }
  S() : n(0) {}
  const C *data() const { return nullptr; }
  size_type len() const { return 5; }
  int n = 0;
};
template <class C>
template <bool B>
void S<C>::con(const C *, size_type k) {
  n = k + B;
}
int main() {
  S<char> s;
  S<char> t(s);
  return t.n == 6 ? 0 : 1;
}
