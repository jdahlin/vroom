/* A program looks for __ARM_FEATURE_FP16_SCALAR_ARITHMETIC and _BF16 and then
 * includes <arm_fp16.h> and <arm_bf16.h>, which are vroom's own.
 *
 * TARGET: aarch64-unknown-linux-gnu
 * FLAGS: -march=armv8.6-a+fp16 -ffreestanding -nostdinc -Isrc/headers -Isrc/headers/freestanding
 * MATCH: _Z4halfDh: (.*\n)*\t?fabs h
 * MATCH: _Z5brainf: (.*\n)*\t?bfcvt h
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
