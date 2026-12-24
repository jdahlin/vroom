/* Vector operators, comparisons, choices, conversions, shuffles and copies are whole-register
 * instructions (codegen/lane-operations.cpp) from sema2 too; at -O0 a condition's && is branched on
 * and a pointer difference is one arithmetic shift (x64-sema2-o0.cpp).
 *
 * Why: sema2 computed each lane alone where the old analysis had one instruction: a compare of
 * four floats was 32 instructions, a choice 57, a conversion 20.  Skia's stages are these.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * FLAGS: -std=c++20 -fsema2
 * MATCH: less: cmpps\s
 * NO-MATCH: less: ucomiss|\(%rsp\)
 * MATCH: pick: pand
 * NO-MATCH: pick: xorl|\(%rsp\)
 * MATCH: convert: cvttps2dq
 * NO-MATCH: convert: cvttss2si|\(%rsp\)
 * MATCH: half: addps
 * NO-MATCH: half: addss|\(%rsp\)
 * MATCH: scaled: mulps
 * NO-MATCH: scaled: mulss|\(%rsp\)
 * MATCH: spread: punpcklbw
 * NO-MATCH: spread: movb|\(%rsp\)
 * NO-MATCH: copied: memcpy
 */
typedef float F2 __attribute__((vector_size(8)));
typedef float F4 __attribute__((vector_size(16)));
typedef int I4 __attribute__((vector_size(16)));
typedef unsigned char B4 __attribute__((vector_size(4)));
typedef unsigned char B16 __attribute__((vector_size(16)));
extern "C" {
I4 less(F4 a, F4 b) { return a < b; }
F4 pick(I4 m, F4 a, F4 b) { return m ? a : b; }
I4 convert(F4 a) { return __builtin_convertvector(a, I4); }
F2 half(F2 a, F2 b) { return a + b; }
F4 scaled(F4 a, float b) { return a * b; }
void spread(const B4 *a, B16 *o)
{
    *o = __builtin_shufflevector(*a, *a, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3);
}
void copied(void *to, const void *from) { __builtin_memcpy(to, from, 128); }
}
