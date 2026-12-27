/* __builtin_convertvector between lanes of 1, 2 and 4 bytes with SSE2 alone: unpacks, shifts and
 * packs of whole registers (arch/x64/codegen/lane-operations.cpp, convert_by_halves).
 *
 * Why: AVX2 and up had them; without it each lane was loaded, converted and stored, and the next
 * load waited for the stores (Skia's skvx::cast: the gradient and the small blurs, ten times
 * clang's cycles).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * MATCH: float_to_byte: cvttps2dq
 * MATCH: float_to_byte: packuswb
 * NO-MATCH: float_to_byte: cvttss2si|pand|pslld|\(%rsp\)
 * MATCH: dword_to_byte: pand
 * MATCH: dword_to_byte: packuswb
 * NO-MATCH: dword_to_byte: movb|\(%rsp\)
 * MATCH: dword_to_word: psrad\s+\$16
 * MATCH: dword_to_word: packssdw
 * MATCH: byte_to_float: punpcklbw
 * MATCH: byte_to_float: cvtdq2ps
 * NO-MATCH: byte_to_float: cvtsi2ss|movzbl|\(%rsp\)
 * MATCH: signed_byte_to_dword: psrad\s+\$16
 * NO-MATCH: signed_byte_to_dword: movsbl|\(%rsp\)
 * MATCH: unsigned_to_float: subps
 * NO-MATCH: unsigned_to_float: cvtsi2ss|\(%rsp\)
 * MATCH: float_to_unsigned: psrad\s+\$31
 * NO-MATCH: float_to_unsigned: cvttss2si|\(%rsp\)
 */
typedef float F4 __attribute__((vector_size(16)));
typedef unsigned char B4 __attribute__((vector_size(4)));
typedef signed char C4 __attribute__((vector_size(4)));
typedef unsigned short S4 __attribute__((vector_size(8)));
typedef unsigned U4 __attribute__((vector_size(16)));
typedef int I4 __attribute__((vector_size(16)));
extern "C" {
void float_to_byte(const F4 *a, B4 *b) { *b = __builtin_convertvector(*a, B4); }
void dword_to_byte(const U4 *a, B4 *b) { *b = __builtin_convertvector(*a, B4); }
void dword_to_word(const U4 *a, S4 *b) { *b = __builtin_convertvector(*a, S4); }
void byte_to_float(const B4 *a, F4 *b) { *b = __builtin_convertvector(*a, F4); }
void signed_byte_to_dword(const C4 *a, I4 *b) { *b = __builtin_convertvector(*a, I4); }
void unsigned_to_float(const U4 *a, F4 *b) { *b = __builtin_convertvector(*a, F4); }
void float_to_unsigned(const F4 *a, U4 *b) { *b = __builtin_convertvector(*a, U4); }
}
