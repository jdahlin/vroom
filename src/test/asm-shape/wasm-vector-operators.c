/* The operators of vector types are simd128's instructions, not one scalar
 * operation per lane, and what <wasm_simd128.h> writes as shuffles,
 * conversions and element lists is the one instruction it stands for.
 * wasm-vector-operators-cxx.cpp is this as C++.
 *
 * TARGET: wasm32-unknown-emscripten
 * FLAGS: -msimd128
 * LEVEL: -O2
 * MATCH: multiply_add: .*(.*\n)*?\tlocal.get\t0\n\tlocal.get\t1\n\tf32x4.mul\n\tlocal.get\t2\n\tf32x4.add\n
 * TEXT: compare: i8x16.lt_u
 * NO-TEXT: compare: extract_lane
 * TEXT: scaled: f32x4.splat
 * TEXT: scaled: f32x4.mul
 * TEXT: to_int: i32x4.trunc_sat_f32x4_s
 * NO-TEXT: to_int: extract_lane
 * TEXT: interleave: i8x16.shuffle
 * NO-TEXT: interleave: extract_lane
 * TEXT: extend_high: i32x4.extend_high_i16x8_s
 * NO-TEXT: extend_high: splat
 * NO-TEXT: extend_high: local.tee
 * TEXT: product_low: i32x4.extmul_low_i16x8_s
 * NO-TEXT: product_low: i32x4.mul
 * TEXT: without: v128.andnot
 * TEXT: saturated: i16x8.add_sat_s
 * NO-TEXT: saturated: v128.xor
 * TEXT: population: i8x16.popcnt
 * NO-TEXT: population: i8x16.shr_u
 * TEXT: every: i8x16.splat
 * NO-TEXT: every: i32.shl
 * TEXT: shifted: i32x4.shl
 * NO-TEXT: shifted: i32.and
 * NO-TEXT: cleared: memory.
 * TEXT: cleared: .store
 */
#ifdef __cplusplus
#define EXPORT extern "C"
#else
#define EXPORT
#endif
typedef float f32x4 __attribute__((vector_size(16)));
typedef int i32x4 __attribute__((vector_size(16)));
typedef unsigned char u8x16 __attribute__((vector_size(16)));
typedef signed char i8x16 __attribute__((vector_size(16)));
typedef short i16x8 __attribute__((vector_size(16)));
typedef short i16x4 __attribute__((vector_size(8)));

EXPORT f32x4 multiply_add(f32x4 a, f32x4 b, f32x4 c)
{
    return a * b + c;
}
EXPORT i8x16 compare(u8x16 a, u8x16 b)
{
    return a < b;
}
EXPORT f32x4 scaled(f32x4 a, float by)
{
    return a * by;
}
EXPORT i32x4 to_int(f32x4 a)
{
    return __builtin_convertvector(a, i32x4);
}
EXPORT f32x4 interleave(f32x4 a, f32x4 b)
{
    return __builtin_shufflevector(a, b, 0, 4, 1, 5);
}
EXPORT i32x4 extend_high(i16x8 a)
{
    return __builtin_convertvector((i16x4){a[4], a[5], a[6], a[7]}, i32x4);
}
EXPORT i32x4 product_low(i16x8 a, i16x8 b)
{
    return __builtin_convertvector((i16x4){a[0], a[1], a[2], a[3]}, i32x4) *
           __builtin_convertvector((i16x4){b[0], b[1], b[2], b[3]}, i32x4);
}
EXPORT i32x4 without(i32x4 a, i32x4 b)
{
    return a & ~b;
}
EXPORT i16x8 saturated(i16x8 a, i16x8 b)
{
    return __builtin_elementwise_add_sat(a, b);
}
EXPORT u8x16 population(u8x16 a)
{
    return __builtin_elementwise_popcount(a);
}
EXPORT u8x16 every(unsigned char v)
{
    return (u8x16){v, v, v, v, v, v, v, v, v, v, v, v, v, v, v, v};
}
EXPORT i32x4 shifted(i32x4 a, int count)
{
    return a << (count & 31);
}
struct words {
    long long word[4];
};
EXPORT void cleared(struct words *p)
{
    const struct words none = {{0}};
    *p = none;
}
