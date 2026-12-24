/* Eight bytes copied into, or out of, a vector go straight there: not by way of an integer
 * register, nor of a slot of which only half is written.  Two computed halves are stored as one.
 *
 * Why: SkMatrixPriv::MapRect loads each column so (quick_reject, 1.57 times clang's cycles),
 * SkMatrix::Affine_vpts its last point (mappt_p_affine_scale_trans, 1.58: the load of 16 bytes
 * waited for the store of 8), and SkPath::isRect copied a rectangle that had been stored in halves
 * (path_isrect_trivial, 1.86).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * NO-OPERAND: splat: %r[a-c]x
 * NO-OPERAND: tail: %rsp|%r[a-c]x
 * WITH: two: unpcklpd
 * WITH: two: movups
 * WITHOUT: two: movsd
 * WITH: finite: setnp
 * WITHOUT: finite: sete|andb
 * WITH: differ: xorl
 * WITHOUT: differ: testl
 */
typedef float V4 __attribute__((vector_size(16)));
typedef float V2 __attribute__((vector_size(8)));
typedef long L2 __attribute__((vector_size(16)));
extern "C" V4 splat(const float *p)
{
    long both;
    __builtin_memcpy(&both, p, 8);
    return (V4)(L2){both, both};
}
extern "C" void tail(float *d, const float *s, V4 k)
{
    V4 v;
    __builtin_memcpy(&v, s, 8);
    v = v * k;
    __builtin_memcpy(d, &v, 8);
}
extern "C" void two(float *r, V2 a, V2 b)
{
    V2 low = a + b, high = a - b;
    __builtin_memcpy(r, &low, 8);
    __builtin_memcpy(r + 2, &high, 8);
}
extern "C" bool finite(const float *p)
{
    float product = 0;
    product *= p[0];
    product *= p[1];
    return product == product;
}
extern "C" bool differ(int a, int b) { return (a ^ b) != 0; }
