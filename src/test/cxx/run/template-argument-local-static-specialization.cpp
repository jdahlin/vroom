// [temp.arg.nontype]/2 (C++17): a static constexpr local of a function template
// specialization as a reference template argument (protobuf's Prefetch kScaledOpts)
struct Opts { int n; };
template <const Opts& O> inline int Line(int i) { return O.n + i; }
template <typename T>
inline int Pre(int i) {
  static constexpr Opts kScaled = {static_cast<int>(sizeof(T))};
  int s = 0;
  for (int l = 0; l < kScaled.n; ++l) s += Line<kScaled>(l);
  return s + i;
}
int main() { return Pre<int>(0) - (4 * 4 + 6); }
