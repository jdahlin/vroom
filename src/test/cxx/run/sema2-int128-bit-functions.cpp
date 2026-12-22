// std: c++20
/* cxx-run-flags: -fsema2 */
/* cxx-run-requires: os!=windows */
/* [impl.clang] the bit, rotation and alignment builtins of __int128 */
extern "C" int printf(const char*, ...);
typedef unsigned __int128 U; typedef __int128 I;
static unsigned long long hash = 14695981039346656037ULL;
static void p(U v) { hash = (hash ^ (unsigned long long)(v >> 64)) * 1099511628211ULL; hash = (hash ^ (unsigned long long)v) * 1099511628211ULL; }
template<class T> constexpr U all(T x, int k) {
  U h = 0; auto m = [&](U v) { h = h * 1000003 + v; };
  m(__builtin_popcountg((U)x)); m(__builtin_clzg((U)x, 777)); m(__builtin_ctzg((U)x, 888)); m(__builtin_bswapg(x)); m(__builtin_bitreverseg((U)x));
  m(__builtin_stdc_bit_width((U)x)); m(__builtin_stdc_bit_floor((U)x)); m(__builtin_stdc_bit_ceil((U)x)); m(__builtin_stdc_count_ones((U)x)); m(__builtin_stdc_count_zeros((U)x));
  m(__builtin_stdc_first_leading_one((U)x)); m(__builtin_stdc_first_leading_zero((U)x)); m(__builtin_stdc_first_trailing_one((U)x)); m(__builtin_stdc_first_trailing_zero((U)x));
  m(__builtin_stdc_has_single_bit((U)x)); m(__builtin_stdc_leading_zeros((U)x)); m(__builtin_stdc_leading_ones((U)x)); m(__builtin_stdc_trailing_zeros((U)x)); m(__builtin_stdc_trailing_ones((U)x));
  m(__builtin_stdc_rotate_left((U)x, k)); m(__builtin_stdc_rotate_right((U)x, k)); m(__builtin_stdc_rotate_left((unsigned)(U)x, (U)k)); m(__builtin_stdc_rotate_right((U)x, (U)k));
  m(__builtin_align_up((U)x, 64)); m(__builtin_align_down((U)x, (U)1 << (k % 100))); m(__builtin_is_aligned((U)x, 16)); m((U)__builtin_align_up(x, 8));
  return h;
}
int main() {
  volatile int one = 1;
  U vals[] = {0, 1, 2, 3, (U)1 << 63, (U)1 << 64, ((U)1 << 64) - 1, (U)1 << 127, (U)-1, (U)-2, ((U)0x123456789abcdefULL << 64) | 0xfedcba9876543210ULL, 100, (U)1 << 100};
  for (int i = 0; i < 13; i++) for (int kk = 0, k = 0; kk < 8; kk++, k = kk == 1 ? 1 : kk == 2 ? 63 : kk == 3 ? 64 : kk == 4 ? 65 : kk == 5 ? 127 : kk == 6 ? 128 : 200) { p(all(vals[i] * one, k * one)); p(all((I)vals[i] * one, k)); }
  constexpr U c1 = all((U)12345 << 90, 7), c2 = all((I)-3, 100), c3 = all((U)0, 0), c4 = all((U)-1, 64);
  printf("%llx\n", hash); p(c1); p(c2); p(c3); p(c4); printf("%llx\n", hash);
}
