/* __builtin_shufflevector of and to vectors of 4 and 8 bytes, and in orders no one instruction has.
 *
 * Why: only shuffles of whole registers by one instruction had it; the others took each lane out of
 * memory and stored it, 49 instructions for two halves joined, and the next load of the vector
 * waited for the stores.  Skia's skvx::join and its alphas spread over pixels are these
 * (blit_mask_d32_a8_black: half the time of the small blurs).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * MATCH: join: punpcklqdq
 * NO-MATCH: join: movb|\(%rsp\)
 * MATCH: spread: punpcklbw\s+%xmm0, %xmm0\n(.*\n)*\s+punpcklwd\s+%xmm0, %xmm0
 * NO-MATCH: spread: movb|\(%rsp\)
 * MATCH: upper: pshufd
 * NO-MATCH: upper: \(%rsp\)
 *
 * The mask of pshufb is its memory operand.
 * MATCH: alphas: pshufb\s+\.LCPV\d+_\d+\(%rip\), %xmm0
 * NO-MATCH: alphas: movb|\(%rsp\)
 * MATCH: backwards: pshufb
 * MATCH: of_two: pshufb
 * MATCH: of_two: por
 *
 * Never: pshufb where the function may not use SSSE3.
 * NO-MATCH: alphas_sse2: pshufb
 */
typedef unsigned char B4 __attribute__((vector_size(4)));
typedef unsigned char B8 __attribute__((vector_size(8)));
typedef unsigned char B16 __attribute__((vector_size(16)));
typedef float F2 __attribute__((vector_size(8)));
typedef float F4 __attribute__((vector_size(16)));
#define SSSE3 __attribute__((target("ssse3")))
#define ALPHAS 3, 3, 3, 3, 7, 7, 7, 7, 11, 11, 11, 11, 15, 15, 15, 15
extern "C" {
void join(const B8 *a, const B8 *b, B16 *o)
{
    *o = __builtin_shufflevector(*a, *b, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15);
}
void spread(const B4 *a, B16 *o)
{
    *o = __builtin_shufflevector(*a, *a, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3);
}
void upper(const F4 *a, F2 *o) { *o = __builtin_shufflevector(*a, *a, 2, 3); }
SSSE3 void alphas(const B16 *a, B16 *o) { *o = __builtin_shufflevector(*a, *a, ALPHAS); }
SSSE3 void backwards(const B4 *a, B4 *o) { *o = __builtin_shufflevector(*a, *a, 3, 2, 1, 0); }
SSSE3 void of_two(const B16 *a, const B16 *b, B16 *o)
{
    *o = __builtin_shufflevector(*a, *b, 0, 17, 5, 30, 1, 2, 19, 8, 7, 7, 22, 11, 3, 31, 16, 9);
}
void alphas_sse2(const B16 *a, B16 *o) { *o = __builtin_shufflevector(*a, *a, ALPHAS); }
}
