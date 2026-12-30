/* AAPCS64: <arm_neon.h>'s types are mangled by their names, __Int8x16_t, and distinct from GCC's vectors
 * of the same lanes; the scalable extension's are vendor types.  What glibc's <math.h> declares
 * (aarch64_vector_pcs) is called as another function.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O1
 * MATCH: _Z4namev: _Z5namedu13__SVFloat32_tPu10__SVBool_t
 * MATCH: _Z4both13__Float32x4_tDv4_fS_S0_: \tret\n
 * MATCH: _Z4both12__Poly64x2_t11__Int8x16_t14__Bfloat16x8_t12__Uint16x4_t: \tret\n
 * MATCH: _Z5calls13__Float32x4_t: \tbl\t_ZGVnN4v_f\n
 */
typedef __attribute__((neon_vector_type(4))) float float32x4;
typedef __attribute__((vector_size(16))) float gnu;
typedef __attribute__((neon_polyvector_type(2))) unsigned long poly64x2;
typedef __attribute__((neon_vector_type(16))) signed char int8x16;
typedef __attribute__((neon_vector_type(8))) __bf16 bfloat16x8;
typedef __attribute__((neon_vector_type(4))) unsigned short uint16x4;
void both(float32x4, gnu, float32x4, gnu)
{
}
void both(poly64x2, int8x16, bfloat16x8, uint16x4)
{
}
__SVFloat32_t named(__SVFloat32_t, __SVBool_t *);
auto name()
{
    return named;
}
extern "C" __attribute__((aarch64_vector_pcs)) float32x4 _ZGVnN4v_f(float32x4);
float32x4 calls(float32x4 v)
{
    return _ZGVnN4v_f(v) + v;
}
