/* cxx-run-requires: os!=windows */
/* (clang has no __float128 on x86_64-pc-windows-msvc) */
/* [ext:gnu_float128]: __float128 arithmetic, comparisons, compound
   assignment and conversions to and from integers and double, also through
   a function template (llvm-libc's cpp::max<float128> in V8's ieee754.cc);
   values are not folded */
/* (x86-64 only: clang has no __float128 on aarch64; there the program
   does nothing) */
#if defined(__x86_64__)
template <class T> constexpr const T &mx(const T &a, const T &b) { return a < b ? b : a; }
__float128 add(__float128 a, __float128 b) { return a + b; }
__float128 mul(__float128 a, double b) { return a * b; }
__float128 neg(__float128 a) { return -a; }
__float128 from_int(long long i) { return i; }
long long to_int(__float128 q) { return static_cast<long long>(q); }
double to_double(__float128 q) { return static_cast<double>(q); }
bool lt(__float128 a, __float128 b) { return a < b; }
__float128 acc(__float128 x) { x += 1; x *= 2; return x; }
constexpr unsigned __int128 two_bits = static_cast<unsigned __int128>(0x4000) << 112;
double twice_three() {
  constexpr __float128 two = __builtin_bit_cast(__float128, two_bits);
  __float128 x = two * 3;
  return static_cast<double>(x);
}
static_assert(__builtin_bit_cast(unsigned __int128, __builtin_bit_cast(__float128, two_bits)) == two_bits);
constexpr __float128 one_and_half = __builtin_bit_cast(__float128, static_cast<unsigned __int128>(0x3fff8) << 108);
const __float128 *address() { return &one_and_half; }
int main()
{
  if (twice_three() != 6.0) return 9;
  if (static_cast<double>(*address()) != 1.5) return 10;
  __float128 a = 1.5, b = 2.25;
  if (to_double(add(a, b)) != 3.75) return 1;
  if (to_double(mul(a, 4.0)) != 6.0) return 2;
  if (to_double(neg(a)) != -1.5) return 3;
  if (to_int(from_int(-7)) != -7) return 4;
  if (!lt(a, b) || lt(b, a)) return 5;
  if (to_double(mx(a, b)) != 2.25) return 6;
  if (to_double(acc(a)) != 5.0) return 7;
  __float128 big = from_int(1LL << 62) * 4;
  if (to_double(big / 8) != static_cast<double>(1LL << 61)) return 8;
  return 0;
}
#else
int main() { return 0; }
#endif
