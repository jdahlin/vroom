// [expr.unary.op]/3, [expr.const]: taking the address of a reference
// returned by a constexpr call into a non-constexpr static array keeps
// the pointer into that array, so pointer subtraction works.
struct S {
  int arr[10];
  constexpr int &get(int n) { return arr[n]; }
  constexpr const int &get(int n) const { return arr[n]; }
};

S s;
const S &sr = s;
static_assert(&s.get(4) - &sr.get(2) == 2, "");
