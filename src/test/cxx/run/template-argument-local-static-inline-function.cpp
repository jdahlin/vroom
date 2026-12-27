// [temp.arg.nontype]/2 (C++17): a reference template argument naming a static
// constexpr local of an inline function (protobuf's Prefetch<kOpts>)
struct Opts {
  enum Unit { kBytes, kLines };
  struct Amount { const unsigned long num = 1; const Unit unit = kLines; };
  Amount num;
  Amount from;
};
template <const Opts& kOpts>
inline int Pre(const void*) { return static_cast<int>(kOpts.num.num + kOpts.from.num); }
inline int f(const void* p) {
  static constexpr Opts kOpts = { {5, Opts::kLines}, {1, Opts::kLines} };
  return Pre<kOpts>(p);
}
int main() { return f(0) - 6; }
