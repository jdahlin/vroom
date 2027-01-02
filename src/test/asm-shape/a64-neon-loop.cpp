/* An intrinsic of <arm_neon.h> is an instruction to the passes, in C++ as in C: the sums of a loop stay in their
 * registers, one that changes its destination changes the sum, and the low half of a vector is no copy of it.
 *
 * Why: each was an asm statement, its operands in registers of their own from v16 on, and the loop of four rounds
 * around it was kept (Stockfish's networks: 1.6 times clang's instructions).
 *
 * TARGET: aarch64-linux-gnu
 * FLAGS: -ffreestanding
 * LEVEL: -O2 -O3
 * NO-MATCH: _Z3addP11__Int32x4_tPK11__Int8x16_ti: 0x4ea[0-9a-f]1c[0-9a-f]+\n
 * MATCH: _Z3addP11__Int32x4_tPK11__Int8x16_ti: (.*\n)*?(.*0x4e6068a0\n(.*\n)*?.*0x4e6068a[1-3]\n)
 * NO-MATCH: _Z3addP11__Int32x4_tPK11__Int8x16_ti: //APP
 * MATCH: _Z4kept11__Int16x8_t: //APP
 * NO-MATCH: _Z6narrow11__Int16x4_t11__Int32x4_t: //APP
 */
#include <arm_neon.h>

void add(int32x4_t *sums, const int8x16_t *weights, int n)
{
    for (int j = 0; j < n; j++) {
        int8x16_t v = weights[j];
        for (int k = 0; k < 4; k++) {
            int8x16_t w = weights[j + k];
            int16x8_t low = vmull_s8(vget_low_s8(v), vget_low_s8(w));
            int16x8_t high = vmull_high_s8(v, w);
            sums[k] = vpadalq_s16(sums[k], vpaddq_s16(low, high));
        }
    }
}

int16x8_t narrow(int16x4_t low, int32x4_t high)
{
    return vqshrn_high_n_s32(low, high, 3);
}

/* (one whose operand must be in v0 to v15 is for the allocator of an asm) */
int16x8_t kept(int16x8_t a)
{
    int16x8_t doubled;
    __asm__("mul %0.8h, %1.8h, %2.h[1]" : "=w"(doubled) : "w"(a), "x"(a));
    return doubled;
}
