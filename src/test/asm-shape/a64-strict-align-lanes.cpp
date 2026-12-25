/* -mstrict-align: two lanes side by side are one store only where 16 bytes are aligned.
 *
 * Why: vir/pass/pair-stores.cpp made one `str q0` of two doubles at an address aligned by 8, which
 * faults where unaligned accesses do (clang makes two stores too).  The stores are .inst here.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -mstrict-align
 * NO-MATCH: _Z4pairPdDv2_d: \.inst\t0x3d800000
 * MATCH: _Z4pairPdDv2_d: \.inst\t0xfd000400
 * MATCH: _Z7alignedP7AlignedDv2_d: \.inst\t0x3d800000
 */
typedef double Two __attribute__((vector_size(16)));
struct alignas(16) Aligned {
    double x, y;
};
void pair(double *p, Two v)
{
    p[0] = v[0];
    p[1] = v[1];
}
void aligned(Aligned *p, Two v)
{
    p->x = v[0];
    p->y = v[1];
}
