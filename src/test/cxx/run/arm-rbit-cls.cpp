// __builtin_arm_rbit, rbit64, cls, cls64, clz and clz64 (arm_acle.h's __rbit,
// __cls, __clz) are the bit reversal, the count of redundant sign bits and the
// count of leading zeros, which is the operand's width for zero.
#if defined(__aarch64__)
#include <stdint.h>

static uint32_t reverse32(uint32_t x)
{
    return __builtin_arm_rbit(x);
}
static uint64_t reverse64(uint64_t x)
{
    return __builtin_arm_rbit64(x);
}
static unsigned sign32(uint32_t x)
{
    return __builtin_arm_cls(x);
}
static unsigned sign64(uint64_t x)
{
    return __builtin_arm_cls64(x);
}
static unsigned zeros32(uint32_t x)
{
    return __builtin_arm_clz(x);
}
static unsigned zeros64(uint64_t x)
{
    return __builtin_arm_clz64(x);
}

int main()
{
    if (reverse32(1) != 0x80000000u || reverse32(0x12345678) != 0x1e6a2c48u)
        return 1;
    if (reverse64(1) != 0x8000000000000000ull ||
        reverse64(0xf0) != 0x0f00000000000000ull)
        return 2;
    if (sign32(0) != 31)
        return 31;
    if (sign32(1) != 30)
        return 32;
    if (sign32(0xffffffffu) != 31)
        return 33;
    if (
        sign32(0x80000000u) != 0)
        return 3;
    if (sign64(0) != 63 || sign64(1) != 62 || sign64(~0ull) != 63)
        return 4;
    if (sign64(0x8000000000000000ull) != 0 || sign32(0xfffffff0u) != 27)
        return 5;
    if (zeros32(0) != 32 || zeros32(1) != 31 || zeros32(0x80000000u) != 0)
        return 6;
    if (zeros64(0) != 64 || zeros64(1) != 63 || zeros64(~0ull) != 0)
        return 7;
    return 0;
}
#else
int main()
{
    return 0;
}
#endif
