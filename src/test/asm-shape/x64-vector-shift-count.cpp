/* A vector shifted by one count: the whole register by an instruction, with the count in it when
 * it is a constant, also one that only inlining makes a constant.
 *
 * Why: such a shift took each lane out of memory, shifted it and stored it, and the next load of
 * the vector waited for the stores (Skia's skvx: the small blurs took seven to thirteen times
 * clang's cycles).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * MATCH: by_variable: psrad\s+%xmm
 * NO-MATCH: by_variable: sarl|\(%rsp\)
 * MATCH: left_by_variable: pslld\s+%xmm
 * NO-MATCH: left_by_variable: shll|\(%rsp\)
 * MATCH: inlined: psrlw\s+\$8, %xmm
 * NO-MATCH: inlined: psrlw\s+%xmm|movq|movd|\(%rsp\)
 *
 * All that the shift leaves fits a byte: no mask in front of the pack.
 * MATCH: narrowed: psrlw\s+\$8, %xmm
 * MATCH: narrowed: packuswb
 * NO-MATCH: narrowed: pand|\(%rsp\)
 *
 * Never: a shift by less leaves bits above the byte, and an arithmetic one the sign's.
 * MATCH: masked: psrlw\s+\$7, %xmm
 * MATCH: masked: pand
 * MATCH: masked_sign: psraw\s+\$8, %xmm
 * MATCH: masked_sign: pand
 */
typedef unsigned short S8 __attribute__((vector_size(16)));
typedef short W8 __attribute__((vector_size(16)));
typedef int I4 __attribute__((vector_size(16)));
typedef unsigned char B8 __attribute__((vector_size(8)));
static inline S8 down(const S8 &x, int k) { return x >> k; }
extern "C" {
I4 by_variable(I4 x, int k) { return x >> k; }
I4 left_by_variable(I4 x, int k) { return x << k; }
S8 inlined(S8 x) { return down(x, 8); }
void narrowed(const S8 *x, B8 *to) { *to = __builtin_convertvector(down(*x, 8), B8); }
void masked(const S8 *x, B8 *to) { *to = __builtin_convertvector(down(*x, 7), B8); }
void masked_sign(const W8 *x, B8 *to) { *to = __builtin_convertvector(*x >> 8, B8); }
}
