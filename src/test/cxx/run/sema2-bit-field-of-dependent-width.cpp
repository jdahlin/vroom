/* cxx-run-flags: -std=c++20 -fsema2 */
/* [class.bit]/1, [temp.dep.expr]: the width is a static member of the
   dependent type, whose type the instantiation says */
using size_t = decltype(sizeof 0);
template <typename I, size_t N> struct P {
  static constexpr I a = 7;
  static constexpr I b = (N - a) / 2;
  static constexpr I c = b + 1;
  I h2 : a;
  I so : b;
  I h1 : c;
};
static_assert(sizeof(P<unsigned, 32>) == 4);
int main() { P<unsigned long, 64> p{1, 2, 3}; return p.h2 + p.so + p.h1 - 6; }
