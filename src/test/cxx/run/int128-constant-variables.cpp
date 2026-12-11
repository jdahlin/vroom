/* cxx-run-flags: -std=c++17 */
// [expr.const]/4: constexpr variables and static data members of a 128-bit integer type whose
// values 64 bits do not hold (libc++'s numeric_limits<__int128>::__min and __max): usable in
// constant expressions, constant-initialized as data
typedef unsigned __int128 UInt128;
typedef __int128 Int128;
constexpr const UInt128 big = ~UInt128(0) - 5;
template <class T> struct lim {
  static constexpr bool sg = T(-1) < T(0);
  static constexpr int digits = sizeof(T) * 8 - sg;
  static constexpr T mn = sg ? T(T(1) << digits) : 0;
  static constexpr T mx = sg ? T(T(~0) ^ mn) : T(~0);
  static constexpr int digits10 = static_cast<int>((digits * 1936274LL) / 6432163);
  static constexpr T max() { return mx; }
};
template <class T> struct traits {
  static constexpr int width = lim<T>::digits10 + 1;
};
static_assert(lim<Int128>::mx > 0, "");
static_assert(lim<Int128>::mn < 0, "");
static_assert(lim<Int128>::mn + lim<Int128>::mx == -1, "");
static_assert(lim<UInt128>::max() == big + 5, "");
static_assert((lim<UInt128>::mx >> 64) == ~0ULL, "");
static_assert(traits<UInt128>::width == 39, "");
int main() {
  UInt128 b = big;
  Int128 m = lim<Int128>::mn;
  const Int128 &r = lim<Int128>::mx;
  UInt128 top = lim<UInt128>::max();
  return b + 6 == 0 && m < 0 && -(m + 1) == r && top == ~UInt128(0) && traits<UInt128>::width == 39 ? 0 : 1;
}
