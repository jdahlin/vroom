/* A vector seen as lanes of another width is the same register when the first view dies: no mov
 * v.16b (0x4ea01c00 and its registers) behind the addition.
 *
 * Why: found with x86-64's in Skia's mask blend, whose copies between two views of a vector
 * were a fifth of its loop.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * MATCH: _Z5viewsDv4_jS_Dv2_y: \.inst\t0x4ea18400\n\t\.inst\t0x4ee28400
 */
typedef unsigned int dwords __attribute__((vector_size(16)));
typedef unsigned long long quads __attribute__((vector_size(16)));

quads views(dwords x, dwords y, quads z)
{
    return (quads)(x + y) + z;
}
