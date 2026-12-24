/* Copies, divisions by constants and three-operand builtins of 32- and
 * 64-byte vectors stay in vector registers.
 *
 * Why: Skia's low-precision stages divide by 256 after every multiply, its
 * loads are memcpy of a whole vector (or two), and its mad() is
 * _mm512_fmadd_ps.  Each was a call, a division per lane, or an asm around a
 * block of memory that kept every live vector out of the registers.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -march=x86-64-v4 -mprefer-vector-width=512
 * MATCH: over_256: vpsrlw\s+\$8, %ymm0, %ymm0
 * MATCH: over_255: vpmulhuw\s
 * MATCH: over_16: vpsrld\s+\$4, %zmm0, %zmm0
 * MATCH: remainder_16: vpand[dq]?\s
 * MATCH: fused: vfmadd213ps\s
 * NO-MATCH: fused: vmov
 * MATCH: root: vsqrtps\s+%zmm0, %zmm0
 * MATCH: copied_128: vmovdqu64\s
 * NO-MATCH: over_256: div
 * NO-MATCH: over_255: div
 * NO-MATCH: over_16: div
 * NO-MATCH: remainder_16: div
 * NO-MATCH: fused: %rsp
 * NO-MATCH: root: %rsp
 * NO-MATCH: copied_128: call
 *
 * Never: a division of signed lanes by a power of two is no plain shift, a
 * divisor that is not known is a division, and a copy past eight registers
 * is memcpy's.
 * NO-MATCH: signed_over_16: vpsrld\s+\$4, %zmm0, %zmm0
 * MATCH: over_unknown: div
 * MATCH: copied_1024: memcpy
 *
 * To do: a division of 32-bit lanes by another constant is two multiplies of
 * the odd and the even lanes (clang), here still one division per lane.
 * NO-MATCH: over_10: vpmuludq
 * A class of two such vectors is copied in halves of 32 bytes.
 * MATCH: class_copied: vmovups\s+\(%rsi\), %ymm
 */
#include <immintrin.h>
typedef unsigned short U16 __attribute__((ext_vector_type(16)));
typedef unsigned U32 __attribute__((ext_vector_type(16)));
typedef int I32 __attribute__((ext_vector_type(16)));
typedef float F __attribute__((ext_vector_type(16)));
struct Two {
    F a, b;
};

extern "C" {
U16 over_256(U16 v) { return v / 256; }
U16 over_255(U16 v) { return v / 255; }
U32 over_16(U32 v) { return v / 16; }
U32 remainder_16(U32 v) { return v % 16; }
__m512 fused(__m512 a, __m512 b, __m512 c) { return _mm512_fmadd_ps(a, b, c); }
__m512 root(__m512 a) { return _mm512_sqrt_ps(a); }
void class_copied(Two *to, const Two *from) { *to = *from; }
void copied_128(void *to, const void *from)
{
    __builtin_memcpy(to, from, 128);
}
I32 signed_over_16(I32 v) { return v / 16; }
U16 over_unknown(U16 v, unsigned short by) { return v / by; }
void copied_1024(void *to, const void *from)
{
    __builtin_memcpy(to, from, 1024);
}
U32 over_10(U32 v) { return v / 10; }
}
