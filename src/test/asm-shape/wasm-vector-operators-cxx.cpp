/* wasm-vector-operators.c for C++, whose vectors a front end of its own lowers.
 *
 * TARGET: wasm32-unknown-emscripten
 * FLAGS: -std=c++20 -msimd128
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
#include "wasm-vector-operators.c"
