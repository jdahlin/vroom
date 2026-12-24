// x86-operators (arch/x64/vir/operators.cpp): a choice between the two integer values that a
// compare is of is their minimum or maximum, however the front end makes the compare: pcmpgt,
// one with the signs turned over, or the maximum compared with a value (six instructions for
// Skia's clamp of 16-bit lanes).  Signed bytes need SSE4.1: they stay, as does a choice of a value
// that was not compared, and one by equality.
// ROW: x86-operators
// TARGETS: x64
// STAGE: x86-operators
// COUNT: words: vbitsel : 0
// COUNT: words: = x86 : 1
// COUNT: bytes: vbitsel : 0
// COUNT: bytes: = x86 : 1
// COUNT: largest: vbitsel : 0
// COUNT: largest: = x86 : 1
// COUNT: clamp: vbitsel : 0
// COUNT: clamp: = x86 : 1
// COUNT: greater_dwords: vbitsel : 0
// COUNT: greater_dwords: = x86 : 1
// COUNT: by_zero: = x86 : 0
// COUNT: signed_bytes_sse2: vbitsel : 1
// COUNT: other_value: vbitsel : 1
// COUNT: equal: vbitsel : 1
#define V(T, N, B) typedef T N __attribute__((vector_size(B)))
V(short, SW, 16);
V(signed char, SB, 16);
V(unsigned char, UB, 16);
V(unsigned short, UW, 32);
V(unsigned, UD, 16);
#define AVX2 __attribute__((target("avx2")))
extern "C" {
SW words(SW x, SW y) { return x < y ? x : y; }
UB bytes(UB x, UB y) { return x < y ? x : y; }
UB largest(UB x, UB y) { return x >= y ? x : y; }
AVX2 void clamp(UW *x) { *x = *x < 255 ? *x : UW{} + 255; }
AVX2 UD greater_dwords(UD x, UD y) { return x > y ? x : y; }
/* (a shift by 0, how Skia moves a byte to where it is already, is no instruction) */
UD by_zero(UD x) { return x << 0; }
SB signed_bytes_sse2(SB x, SB y) { return x < y ? x : y; }
SW other_value(SW x, SW y, SW z) { return x < y ? x : z; }
SW equal(SW x, SW y) { return x == y ? x : y; }
}
