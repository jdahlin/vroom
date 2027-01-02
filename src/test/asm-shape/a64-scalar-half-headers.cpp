/* A program looks for __ARM_FEATURE_FP16_SCALAR_ARITHMETIC and _BF16 and then
 * includes <arm_fp16.h> and <arm_bf16.h>, which are vroom's own.
 *
 * TARGET: aarch64-unknown-linux-gnu
 * FLAGS: -march=armv8.6-a+fp16 -ffreestanding -nostdinc -Isrc/headers -Isrc/headers/freestanding
 * (the two words: fabs h0, h0 and bfcvt h0, s0)
 * MATCH: _Z4halfDh: 0x1ee0c[0-9a-f]+\b
 * MATCH: _Z5brainf: 0x1e634[0-9a-f]+\b
 */
#if !defined __ARM_FEATURE_FP16_SCALAR_ARITHMETIC || !defined __ARM_FEATURE_BF16
#error "the macros follow -march="
#endif
#include <arm_fp16.h>
#include <arm_bf16.h>

float16_t half(float16_t value)
{
    return vabsh_f16(value);
}
bfloat16_t brain(float value)
{
    return vcvth_bf16_f32(value);
}
