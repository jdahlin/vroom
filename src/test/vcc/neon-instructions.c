/* An asm statement that is one vector instruction is that instruction to the passes (arm64-asm): one that changes its
 * destination while what it held is read again, or is its other operand too, on constants, in a loop, and the ones
 * that stay a statement: volatile, with a register of their own, with a clobber. */
#ifdef __aarch64__
#include <arm_neon.h>

#define NOINLINE __attribute__((noinline))

static int sum(int32x4_t v)
{
    return v[0] + 10 * v[1] + 100 * v[2] + 1000 * v[3];
}

/* a, which the instruction changes, is read after it and by it */
NOINLINE static int again(int32x4_t a, int32x4_t b)
{
    int32x4_t c = vmlaq_s32(a, a, b);
    int32x4_t d = vmlaq_s32(c, a, a);
    return sum(vaddq_s32(a, vsubq_s32(d, c))) + sum(vmlaq_s32(a, a, a));
}

NOINLINE static int constants(void)
{
    const int32x4_t k = {1, 2, 3, 4};
    return sum(vmlaq_s32(k, k, k)) + sum(vbslq_s32(vreinterpretq_u32_s32(k), k, k));
}

/* the result goes where an operand is that lives no longer */
NOINLINE static int over(int32x4_t a, int32x4_t b, int32x4_t *kept)
{
    int32x4_t c = b;
    __asm__("mla %0.4s, %1.4s, %2.4s" : "+w"(c) : "w"(a), "w"(b));
    *kept = b;
    b = c;
    __asm__("mls %0.4s, %1.4s, %2.4s" : "+w"(a) : "w"(b), "w"(c));
    return sum(a);
}

NOINLINE static int loop(const int16x8_t *at, int n)
{
    int32x4_t total = vdupq_n_s32(0);
    for (int i = 0; i < n; i++)
        total = vmlal_s16(total, vget_low_s16(at[i]), vget_high_s16(at[i]));
    return sum(total);
}

NOINLINE static int kept(int32x4_t a)
{
    register int32x4_t fixed __asm__("v20") = a;
    int32x4_t b, c, d;
    __asm__("add %0.4s, %1.4s, v20.4s" : "=w"(b) : "w"(fixed));
    __asm__ volatile("add %0.4s, %1.4s, %1.4s" : "=w"(c) : "w"(b));
    __asm__("movi v3.4s, #1\n\tadd %0.4s, %1.4s, v3.4s" : "=w"(d) : "w"(c) : "v3");
    return sum(d);
}

NOINLINE static long long halves(long long a, int64x2_t b)
{
    int64x1_t low = vget_low_s64(b);
    int64_t both;
    __asm__("add %d0, %d1, %d2" : "=w"(both) : "w"(a), "w"(low));
    return both * 2 + vgetq_lane_s64(b, 1);
}

int main(void)
{
    const int32x4_t a = {1, 2, 3, 4}, b = {2, 0, 1, 3};
    const int16x8_t rows[3] = {{1, 2, 3, 4, 5, 6, 7, 8}, {1, 1, 1, 1, -1, 2, 0, 3}, {0, 0, 2, 0, 0, 0, 1, 0}};
    int32x4_t held;

    if (again(a, b) != 2 * (1 * 2 + 10 * 6 + 100 * 12 + 1000 * 20))
        return 1;
    if (constants() != 21262 + 4321)
        return 2;
    if (over(a, b, &held) != (1 - 16) + 10 * 2 + 100 * (3 - 16) + 1000 * (4 - 225) ||
        sum(held) != 3102)
        return 3;
    if (loop(rows, 3) != (5 - 1) + 10 * (12 + 2) + 100 * (21 + 2) + 1000 * (32 + 3))
        return 4;
    if (kept(a) != 5 + 10 * 9 + 100 * 13 + 1000 * 17)
        return 5;
    if (halves(5, (int64x2_t){7, 9}) != 33)
        return 6;
    return 0;
}
#else
int main(void)
{
    return 0;
}
#endif
