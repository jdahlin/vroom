// [dcl.spec.auto]/2, [over.literal]: a literal operator may have a deduced
// return type (auto).

constexpr auto operator""_dbl(unsigned long long x) { return x * 2; }

static_assert(21_dbl == 42);

int main() { return 0; }
