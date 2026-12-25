/* cxx-run-flags: -std=c++20 -fsema2 */
// [namespace.udecl]/20: the name a using-declaration with typename
// introduces is a typedef-name, so it may stand before ::
struct Traits {
  static constexpr bool moves = true;
  using size_type = long;
};
template <class T> struct Layout {
  using traits = Traits;
};
template <class T> struct Buffer : Layout<T> {
  using typename Layout<T>::traits;
  typename traits::size_type size;
  void swap(Buffer &) noexcept(traits::moves) {}
  int moved() noexcept(!traits::moves || traits::moves) { return traits::moves; }
};
int main() {
  Buffer<int> b;
  b.size = 6;
  b.swap(b);
  return b.moved() == 1 && b.size == 6 && sizeof(b.size) == sizeof(long) &&
                 noexcept(b.moved())
             ? 0
             : 1;
}
