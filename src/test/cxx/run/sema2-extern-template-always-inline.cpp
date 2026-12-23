/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.explicit]/12: after an explicit instantiation declaration an inline
// function is still instantiated; no unit need define an always_inline one
// (the standard library's allocator<char>::allocate)
template <class T> struct A {
  __attribute__((always_inline)) constexpr int one() { return 1; }
  __attribute__((__always_inline__)) int two() { return sizeof(T) + 1; }
};
extern template struct A<char>;
int main() {
  A<char> a;
  return a.one() + a.two() == 3 ? 0 : 1;
}
