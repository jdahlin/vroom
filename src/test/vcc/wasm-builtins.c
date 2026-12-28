/* clang's __builtin_wasm_ functions on vectors and scalars: the lanes each
 * gives for three rows of inputs, as clang 23's program prints them.  Not
 * here: the relaxed ones, whose result is the engine's choice, and those of
 * threads (test/asm-shape/wasm-builtins.c).  test/cxx/run/wasm-builtins.cpp is this as C++. */
/* vcc-requires: os=emscripten */
/* vcc-flags: -msimd128 -mnontrapping-fptoint */
#include <stdio.h>
#include <string.h>
typedef signed char Va __attribute__((vector_size(16)));
typedef unsigned char VC __attribute__((vector_size(16)));
typedef short VN __attribute__((vector_size(16)));
typedef unsigned short Vh __attribute__((vector_size(16)));
typedef int Vi __attribute__((vector_size(16)));
typedef unsigned Vu __attribute__((vector_size(16)));
typedef long long Vw __attribute__((vector_size(16)));
typedef float Vf __attribute__((vector_size(16)));
typedef double Vd __attribute__((vector_size(16)));
static const unsigned long long pool[] = {0x0000000000000000ull,0x7f80ff0180017fffull,0x3ff80000bff00000ull,0x4f0000005f000000ull,0x8000000080000000ull,0xffffffffffffffffull,0x7fc000007ff80000ull,0x123456789abcdef0ull,0x7ff8000000000000ull,0xc3e0000000000000ull,0x43e0000000000000ull,0x41dfffffffc00000ull,0x3fe0000000000000ull,0xbfe00000c0200000ull,0x7f8000003f000000ull,0xfff0000000000000ull,0x8000000000000000ull,0x0123456701234567ull};
static unsigned long long word(int k) { return pool[(unsigned)k % (sizeof pool / sizeof *pool)]; }
#define V(l) static V##l V_##l(int k) { unsigned long long w[2] = {word(k), word(k + 1)}; V##l r; memcpy(&r, w, 16); return r; }
V(a)
V(C)
V(N)
V(h)
V(i)
V(u)
V(w)
V(f)
V(d)
static float sc_f(int k) { unsigned w = word(k) >> 32; float f; memcpy(&f, &w, 4); return f; }
static double sc_d(int k) { unsigned long long w = word(k); double f; memcpy(&f, &w, 8); return f; }
static float safe_f(int k) { return k * 3.75f; }
static double safe_d(int k) { return k * 3.75; }
static int sc_i(int k) { return k; }
static void show(const char *n, const void *p, unsigned size, int kind) {
    unsigned char b[16]; memcpy(b, p, size);
    /* (a NaN's sign and payload are the engine's choice) */
    if (kind == 1) for (unsigned i = 0; i < size; i += 4) { float f; memcpy(&f, b + i, 4); if (f != f) memset(b + i, 0x7f, 4); }
    if (kind == 2) for (unsigned i = 0; i < size; i += 8) { double f; memcpy(&f, b + i, 8); if (f != f) memset(b + i, 0x7f, 8); }
    printf("%s ", n); for (unsigned i = 0; i < size; i++) printf("%02x", b[i]); printf("\n");
}
int main(void) {
  for (int k = 1; k < 18; k += 6) {
    { Vf r = __builtin_wasm_abs_f32x4(V_f(k+0)); show("abs_f32x4", &r, sizeof r, 1); }
    { Vd r = __builtin_wasm_abs_f64x2(V_d(k+0)); show("abs_f64x2", &r, sizeof r, 2); }
    { VN r = __builtin_wasm_abs_i16x8(V_N(k+0)); show("abs_i16x8", &r, sizeof r, 0); }
    { Vi r = __builtin_wasm_abs_i32x4(V_i(k+0)); show("abs_i32x4", &r, sizeof r, 0); }
    { Vw r = __builtin_wasm_abs_i64x2(V_w(k+0)); show("abs_i64x2", &r, sizeof r, 0); }
    { Va r = __builtin_wasm_abs_i8x16(V_a(k+0)); show("abs_i8x16", &r, sizeof r, 0); }
    { int r = __builtin_wasm_all_true_i16x8(V_N(k+0)); show("all_true_i16x8", &r, sizeof r, 0); }
    { int r = __builtin_wasm_all_true_i32x4(V_i(k+0)); show("all_true_i32x4", &r, sizeof r, 0); }
    { int r = __builtin_wasm_all_true_i64x2(V_w(k+0)); show("all_true_i64x2", &r, sizeof r, 0); }
    { int r = __builtin_wasm_all_true_i8x16(V_a(k+0)); show("all_true_i8x16", &r, sizeof r, 0); }
    { int r = __builtin_wasm_any_true_v128(V_a(k+0)); show("any_true_v128", &r, sizeof r, 0); }
    { Vh r = __builtin_wasm_avgr_u_i16x8(V_h(k+0), V_h(k+5)); show("avgr_u_i16x8", &r, sizeof r, 0); }
    { VC r = __builtin_wasm_avgr_u_i8x16(V_C(k+0), V_C(k+5)); show("avgr_u_i8x16", &r, sizeof r, 0); }
    { unsigned r = __builtin_wasm_bitmask_i16x8(V_N(k+0)); show("bitmask_i16x8", &r, sizeof r, 0); }
    { unsigned r = __builtin_wasm_bitmask_i32x4(V_i(k+0)); show("bitmask_i32x4", &r, sizeof r, 0); }
    { unsigned r = __builtin_wasm_bitmask_i64x2(V_w(k+0)); show("bitmask_i64x2", &r, sizeof r, 0); }
    { unsigned r = __builtin_wasm_bitmask_i8x16(V_a(k+0)); show("bitmask_i8x16", &r, sizeof r, 0); }
    { Vi r = __builtin_wasm_bitselect(V_i(k+0), V_i(k+5), V_i(k+10)); show("bitselect", &r, sizeof r, 0); }
    { Vf r = __builtin_wasm_ceil_f32x4(V_f(k+0)); show("ceil_f32x4", &r, sizeof r, 1); }
    { Vd r = __builtin_wasm_ceil_f64x2(V_d(k+0)); show("ceil_f64x2", &r, sizeof r, 2); }
    { Vi r = __builtin_wasm_dot_s_i32x4_i16x8(V_N(k+0), V_N(k+5)); show("dot_s_i32x4_i16x8", &r, sizeof r, 0); }
    { Vi r = __builtin_wasm_extadd_pairwise_i16x8_s_i32x4(V_N(k+0)); show("extadd_pairwise_i16x8_s_i32x4", &r, sizeof r, 0); }
    { Vu r = __builtin_wasm_extadd_pairwise_i16x8_u_i32x4(V_h(k+0)); show("extadd_pairwise_i16x8_u_i32x4", &r, sizeof r, 0); }
    { VN r = __builtin_wasm_extadd_pairwise_i8x16_s_i16x8(V_a(k+0)); show("extadd_pairwise_i8x16_s_i16x8", &r, sizeof r, 0); }
    { Vh r = __builtin_wasm_extadd_pairwise_i8x16_u_i16x8(V_C(k+0)); show("extadd_pairwise_i8x16_u_i16x8", &r, sizeof r, 0); }
    { Vf r = __builtin_wasm_floor_f32x4(V_f(k+0)); show("floor_f32x4", &r, sizeof r, 1); }
    { Vd r = __builtin_wasm_floor_f64x2(V_d(k+0)); show("floor_f64x2", &r, sizeof r, 2); }
    { float r = __builtin_wasm_max_f32(sc_f(k+0), sc_f(k+5)); show("max_f32", &r, sizeof r, 1); }
    { Vf r = __builtin_wasm_max_f32x4(V_f(k+0), V_f(k+5)); show("max_f32x4", &r, sizeof r, 1); }
    { double r = __builtin_wasm_max_f64(sc_d(k+0), sc_d(k+5)); show("max_f64", &r, sizeof r, 2); }
    { Vd r = __builtin_wasm_max_f64x2(V_d(k+0), V_d(k+5)); show("max_f64x2", &r, sizeof r, 2); }
    { float r = __builtin_wasm_min_f32(sc_f(k+0), sc_f(k+5)); show("min_f32", &r, sizeof r, 1); }
    { Vf r = __builtin_wasm_min_f32x4(V_f(k+0), V_f(k+5)); show("min_f32x4", &r, sizeof r, 1); }
    { double r = __builtin_wasm_min_f64(sc_d(k+0), sc_d(k+5)); show("min_f64", &r, sizeof r, 2); }
    { Vd r = __builtin_wasm_min_f64x2(V_d(k+0), V_d(k+5)); show("min_f64x2", &r, sizeof r, 2); }
    { VN r = __builtin_wasm_narrow_s_i16x8_i32x4(V_i(k+0), V_i(k+5)); show("narrow_s_i16x8_i32x4", &r, sizeof r, 0); }
    { Va r = __builtin_wasm_narrow_s_i8x16_i16x8(V_N(k+0), V_N(k+5)); show("narrow_s_i8x16_i16x8", &r, sizeof r, 0); }
    { Vh r = __builtin_wasm_narrow_u_i16x8_i32x4(V_i(k+0), V_i(k+5)); show("narrow_u_i16x8_i32x4", &r, sizeof r, 0); }
    { VC r = __builtin_wasm_narrow_u_i8x16_i16x8(V_N(k+0), V_N(k+5)); show("narrow_u_i8x16_i16x8", &r, sizeof r, 0); }
    { Vf r = __builtin_wasm_nearest_f32x4(V_f(k+0)); show("nearest_f32x4", &r, sizeof r, 1); }
    { Vd r = __builtin_wasm_nearest_f64x2(V_d(k+0)); show("nearest_f64x2", &r, sizeof r, 2); }
    { Vf r = __builtin_wasm_pmax_f32x4(V_f(k+0), V_f(k+5)); show("pmax_f32x4", &r, sizeof r, 1); }
    { Vd r = __builtin_wasm_pmax_f64x2(V_d(k+0), V_d(k+5)); show("pmax_f64x2", &r, sizeof r, 2); }
    { Vf r = __builtin_wasm_pmin_f32x4(V_f(k+0), V_f(k+5)); show("pmin_f32x4", &r, sizeof r, 1); }
    { Vd r = __builtin_wasm_pmin_f64x2(V_d(k+0), V_d(k+5)); show("pmin_f64x2", &r, sizeof r, 2); }
    { VN r = __builtin_wasm_q15mulr_sat_s_i16x8(V_N(k+0), V_N(k+5)); show("q15mulr_sat_s_i16x8", &r, sizeof r, 0); }
    { Va r = __builtin_wasm_shuffle_i8x16(V_C(k), V_C(k+3), 0, 31, 2, 17, 4, 5, 28, 7, 8, 9, 10, 11, 30, 13, 14, 16); show("shuffle_i8x16", &r, sizeof r, 0); }
    { Vf r = __builtin_wasm_sqrt_f32x4(V_f(k+0)); show("sqrt_f32x4", &r, sizeof r, 1); }
    { Vd r = __builtin_wasm_sqrt_f64x2(V_d(k+0)); show("sqrt_f64x2", &r, sizeof r, 2); }
    { Va r = __builtin_wasm_swizzle_i8x16(V_a(k+0), V_a(k+5)); show("swizzle_i8x16", &r, sizeof r, 0); }
    { Vf r = __builtin_wasm_trunc_f32x4(V_f(k+0)); show("trunc_f32x4", &r, sizeof r, 1); }
    { Vd r = __builtin_wasm_trunc_f64x2(V_d(k+0)); show("trunc_f64x2", &r, sizeof r, 2); }
    { int r = __builtin_wasm_trunc_s_i32_f32(safe_f(k+0)); show("trunc_s_i32_f32", &r, sizeof r, 0); }
    { int r = __builtin_wasm_trunc_s_i32_f64(safe_d(k+0)); show("trunc_s_i32_f64", &r, sizeof r, 0); }
    { long long r = __builtin_wasm_trunc_s_i64_f32(safe_f(k+0)); show("trunc_s_i64_f32", &r, sizeof r, 0); }
    { long long r = __builtin_wasm_trunc_s_i64_f64(safe_d(k+0)); show("trunc_s_i64_f64", &r, sizeof r, 0); }
    { Vi r = __builtin_wasm_trunc_sat_s_zero_f64x2_i32x4(V_d(k+0)); show("trunc_sat_s_zero_f64x2_i32x4", &r, sizeof r, 0); }
    { Vu r = __builtin_wasm_trunc_sat_u_zero_f64x2_i32x4(V_d(k+0)); show("trunc_sat_u_zero_f64x2_i32x4", &r, sizeof r, 0); }
    { int r = __builtin_wasm_trunc_saturate_s_i32_f32(sc_f(k+0)); show("trunc_saturate_s_i32_f32", &r, sizeof r, 0); }
    { int r = __builtin_wasm_trunc_saturate_s_i32_f64(sc_d(k+0)); show("trunc_saturate_s_i32_f64", &r, sizeof r, 0); }
    { Vi r = __builtin_wasm_trunc_saturate_s_i32x4_f32x4(V_f(k+0)); show("trunc_saturate_s_i32x4_f32x4", &r, sizeof r, 0); }
    { long long r = __builtin_wasm_trunc_saturate_s_i64_f32(sc_f(k+0)); show("trunc_saturate_s_i64_f32", &r, sizeof r, 0); }
    { long long r = __builtin_wasm_trunc_saturate_s_i64_f64(sc_d(k+0)); show("trunc_saturate_s_i64_f64", &r, sizeof r, 0); }
    { int r = __builtin_wasm_trunc_saturate_u_i32_f32(sc_f(k+0)); show("trunc_saturate_u_i32_f32", &r, sizeof r, 0); }
    { int r = __builtin_wasm_trunc_saturate_u_i32_f64(sc_d(k+0)); show("trunc_saturate_u_i32_f64", &r, sizeof r, 0); }
    { Vi r = __builtin_wasm_trunc_saturate_u_i32x4_f32x4(V_f(k+0)); show("trunc_saturate_u_i32x4_f32x4", &r, sizeof r, 0); }
    { long long r = __builtin_wasm_trunc_saturate_u_i64_f32(sc_f(k+0)); show("trunc_saturate_u_i64_f32", &r, sizeof r, 0); }
    { long long r = __builtin_wasm_trunc_saturate_u_i64_f64(sc_d(k+0)); show("trunc_saturate_u_i64_f64", &r, sizeof r, 0); }
    { int r = __builtin_wasm_trunc_u_i32_f32(safe_f(k+0)); show("trunc_u_i32_f32", &r, sizeof r, 0); }
    { int r = __builtin_wasm_trunc_u_i32_f64(safe_d(k+0)); show("trunc_u_i32_f64", &r, sizeof r, 0); }
    { long long r = __builtin_wasm_trunc_u_i64_f32(safe_f(k+0)); show("trunc_u_i64_f32", &r, sizeof r, 0); }
    { long long r = __builtin_wasm_trunc_u_i64_f64(safe_d(k+0)); show("trunc_u_i64_f64", &r, sizeof r, 0); }
  }
  printf("%d\n", __builtin_wasm_memory_size(0) > 0);
  __SIZE_TYPE__ was = __builtin_wasm_memory_grow(0, 1);
  printf("%d\n", __builtin_wasm_memory_size(0) == was + 1);
  return 0;
}
