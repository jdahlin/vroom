//% skip when=os:emscripten why=WebAssembly has no _Float16 or __bf16 (clang refuses them)
// std: c++20
/* [ext:clang_float16] the builtins of _Float16: NaNs with their payloads,
   infinities, classification and comparisons */
#include <stdio.h>
typedef _Float16 H;
static unsigned bits(H h) { return __builtin_bit_cast(unsigned short, h); }
constexpr H k = __builtin_nanf16("0x123"); constexpr H s = __builtin_nansf16("0x45"); constexpr H inf = __builtin_inff16();
static_assert(__builtin_bit_cast(unsigned short, k) == 0x7f23); static_assert(__builtin_huge_valf16() > 1); static_assert(__builtin_isnan(k)); static_assert(__builtin_isinf(inf)); static_assert(!__builtin_issignaling(k) && __builtin_issignaling(s));
int main() { H n = __builtin_nanf16("0x12"), q = __builtin_nanf16("7"), sn = __builtin_nansf16("0x1"), i = __builtin_inff16(), hv = __builtin_huge_valf16();
 volatile H v = -1.5f16; volatile H z = 0; H a = v, b = z, m = __builtin_nanf("");
 printf("%04x %04x %04x %04x %04x %04x %04x %04x\n", bits(n), bits(q), bits(sn), bits(i), bits(hv), bits(k), bits(s), bits(inf));
 printf("%d %d %d %d %d %d %d %d %d %d %d\n", __builtin_isnan(a), __builtin_isinf(i), __builtin_isfinite(a), __builtin_isnormal(a), __builtin_issubnormal((H)1e-7), __builtin_iszero(b), __builtin_issignaling(sn), __builtin_isinf_sign(-i), __builtin_signbit(a), __builtin_isfpclass(a, 8), __builtin_fpclassify(1,2,3,4,5,a));
 printf("%d %d %d %d %d %d\n", __builtin_isgreater(a, b), __builtin_isgreaterequal(a, b), __builtin_isless(a, b), __builtin_islessequal(a, b), __builtin_islessgreater(a, b), __builtin_isunordered(a, m));
}
