/* cxx-run-flags: -std=c++20 -fsema2 */
// [expr.call]/14: a call in a template whose dependent result type is an
// lvalue or rvalue reference with the arguments is a glvalue (the standard
// library's vector::emplace_back returns back())
template <class T> struct Traits {
  using reference = T &;
  using moved = T &&;
};
template <class T> struct V {
  using reference = typename Traits<T>::reference;
  T x;
  template <class... A> reference emplace_back(A &&...a);
  reference back() { return x; }
  typename Traits<T>::moved give() { return static_cast<T &&>(x); }
  typename Traits<T>::moved gone() { return give(); }
};
template <class T>
template <class... A>
typename V<T>::reference V<T>::emplace_back(A &&...a) {
  x = T(static_cast<A &&>(a)...);
  return back();
}
int main() {
  V<int> v{0};
  int &r = v.emplace_back(3);
  r += 1;
  int &&g = v.gone();
  return &r == &v.x && &g == &v.x && g == 4 ? 0 : 1;
}
