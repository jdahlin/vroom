/* A vector whose low half is written on its own is a value, not 16 bytes of the stack; a shuffle
 * of one vector into another register needs no copy first.
 *
 * Why: SkMatrix::Affine_vpts (matrix_mappoints_affine, 1.62 times clang's cycles) keeps its points
 * in an skvx::float4 whose `lo` the odd last point is loaded into: every round of its loop stored
 * the vector, and the last load waited for the store of 8 bytes.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * NO-MATCH: points: \(%rsp
 * NO-MATCH: points: movaps	%xmm[0-9]+, (%xmm[0-9]+)\n	pshufd	\$177,	%xmm[0-9]+, \1
 * WITH: points: pshufd
 */
typedef float V4 __attribute__((vector_size(16)));
struct Half { float v[2]; };
struct alignas(16) Four { Half lo, hi; };
static inline V4 whole(const Four &h)
{
    V4 v;
    __builtin_memcpy(&v, &h, 16);
    return v;
}
extern "C" void points(float *d, const float *s, int n, V4 scale, V4 skew)
{
    Four a;
    const bool odd = n & 1;
    for (n >>= 1; n-- > 0; s += 4, d += 4) {
        __builtin_memcpy(&a, s, 16);
        V4 b = __builtin_shufflevector(whole(a), whole(a), 1, 0, 3, 2);
        V4 r = whole(a) * scale + b * skew;
        __builtin_memcpy(d, &r, 16);
    }
    if (odd) {
        __builtin_memcpy(&a.lo, s, 8);
        V4 b = __builtin_shufflevector(whole(a), whole(a), 1, 0, 3, 2);
        V4 r = whole(a) * scale + b * skew;
        __builtin_memcpy(d, &r, 8);
    }
}
