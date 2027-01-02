/* An intrinsic of <arm_neon.h> is its instruction: the operands stay whole, in the registers they are in.
 *
 * Why: a vector of C was copied as two halves, and every operand of an asm statement, which most intrinsics are, was
 * moved to a register of its own from v16 on: these five were 66 instructions (libgcrypt's Camellia: ten times
 * clang's code).
 *
 * TARGET: aarch64-linux-gnu
 * FLAGS: -ffreestanding
 * LEVEL: -O1 -O2 -O3
 * MATCH: table: 0x4e\w\w1c\w+\n\t\.inst\t0x6f0c0400\n(.|\n)*tbl v[0-9]+\.16b(.|\n)*tbl v[0-9]+\.16b(.|\n)*\.inst\t0x6e\w\w1c\w\w\n
 * NO-MATCH: table: mov
 * MATCH: accumulate: mla v0\.4s, v1\.4s, v2\.4s
 * NO-MATCH: accumulate: mov
 * MATCH: accumulate_last: mla v2\.4s, v0\.4s, v1\.4s
 */
#include <arm_neon.h>
uint8x16_t table(uint8x16_t a, uint8x16_t t, uint8x16_t m)
{
    uint8x16_t low = vandq_u8(a, m), high = vshrq_n_u8(a, 4);
    return veorq_u8(vqtbl1q_u8(t, low), vqtbl1q_u8(t, high));
}
/* the operand that is read and written: in place, or one copy */
uint32x4_t accumulate(uint32x4_t a, uint32x4_t b, uint32x4_t c)
{
    __asm__("mla %0.4s, %1.4s, %2.4s" : "+w"(a) : "w"(b), "w"(c));
    return a;
}
uint32x4_t accumulate_last(uint32x4_t b, uint32x4_t c, uint32x4_t a)
{
    __asm__("mla %0.4s, %1.4s, %2.4s" : "+w"(a) : "w"(b), "w"(c));
    return a;
}
