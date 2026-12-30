// diag-vxx-flags: -std=c++20
// The vector types of Arm's ACLE, as clang: 64 or 128 bits of its element types, no conversion from
// a scalar; and the vectors of the scalable extension, which have no size.
typedef __attribute__((neon_vector_type(3))) int three;
typedef __attribute__((neon_vector_type(8))) int wide;
typedef __attribute__((neon_vector_type(2))) char plain;
typedef __attribute__((neon_polyvector_type(4))) int polynomial;
template <int N> struct dependent {
    typedef __attribute__((neon_vector_type(N))) int type;
};
typedef __attribute__((neon_vector_type(4))) int int32x4;
void uses(int32x4 v)
{
    v = 3;
    int scalar = v;
    !v;
}
int size = sizeof(__SVInt8_t);
__SVFloat32_t global;
struct member {
    __SVBool_t field;
};
__SVInt8_t array[2];
__SVInt8_t *pointer;
__attribute__((aarch64_vector_pcs)) int32x4 declared(int32x4, __SVBool_t);
