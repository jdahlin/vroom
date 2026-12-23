/* The operators of 32- and 64-byte vectors are one instruction of the whole
 * register, not one per lane through memory.
 *
 * Why: Skia's raster pipeline is written with these operators on 16-lane
 * vectors.  Lane by lane its gradient stages ran 30 to 40 times clang's
 * instructions, each result then read back whole, a store-forwarding stall.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * FLAGS: -march=x86-64-v4 -mprefer-vector-width=512
 * MATCH: add: vaddps\s+%zmm1, %zmm0, %zmm0
 * MATCH: less: vcmpps\s+\$1, %zmm1, %zmm0, %k1
 * MATCH: below: vpcmpud\s+\$1, %zmm1, %zmm0, %k1
 * MATCH: shift: vpsrld\s+\$8, %zmm0, %zmm0
 * MATCH: shift_each: vpsllvd\s+%zmm1, %zmm0, %zmm0
 * MATCH: negated: vpxorq\s
 * MATCH: scaled: vpbroadcastd\s+%xmm\d+, %zmm
 * MATCH: widened: vpmovzxwd\s+%ymm0, %zmm0
 * MATCH: narrowed: vpmovdb\s+%zmm0, %xmm0
 * MATCH: least: vpminud\s+%zmm1, %zmm0, %zmm0
 * NO-MATCH: add: %rsp
 * NO-MATCH: less: %rsp
 * NO-MATCH: below: %rsp
 * NO-MATCH: shift: %rsp
 * NO-MATCH: shift_each: %rsp
 * NO-MATCH: negated: %rsp
 * NO-MATCH: scaled: %rsp
 * NO-MATCH: widened: %rsp
 * NO-MATCH: narrowed: %rsp
 * NO-MATCH: least: %rsp
 *
 * Never: x86 has no integer division of vectors, and minps is not
 * __builtin_elementwise_min's minnum.
 * MATCH: divided: idivl
 *
 * To do: a shift of byte lanes is word shifts and a mask (clang), here still
 * one shift per lane.
 * NO-MATCH: bytes_shifted: vpsrlw
 */
typedef float F __attribute__((ext_vector_type(16)));
typedef int I __attribute__((ext_vector_type(16)));
typedef unsigned U __attribute__((ext_vector_type(16)));
typedef unsigned char B __attribute__((ext_vector_type(16)));
typedef unsigned char Bytes __attribute__((ext_vector_type(64)));

extern "C" {
F add(F a, F b) { return a + b; }
I less(F a, F b) { return a < b; }
I below(U a, U b) { return a < b; }
U shift(U a) { return a >> 8; }
U shift_each(U a, U b) { return a << b; }
F negated(F a) { return -a; }
F scaled(F a, float s) { return a * s; }
U widened(B a) { return __builtin_convertvector(a, U); }
B narrowed(U a) { return __builtin_convertvector(a, B); }
U least(U a, U b) { return __builtin_elementwise_min(a, b); }
I divided(I a, I b) { return a / b; }
Bytes bytes_shifted(Bytes a) { return a >> 3; }
}
