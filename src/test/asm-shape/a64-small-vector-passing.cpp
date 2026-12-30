/* [impl.clang] a vector of at most 4 bytes: an argument in a general register,
 * a result in v0: two or four integers widened to fill 8 bytes, halves as they
 * are.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O1
 * FLAGS: -std=c++20 -fvir-verify
 * MATCH: take: \tstr\tw0, \[x1\]\n
 * MATCH: shorts: \torr\tx0, x\d+, x\d+, lsl #32\n
 * MATCH: halves: \t\.inst\t0xbd400000\n
 */
typedef unsigned short Shorts __attribute__((vector_size(4)));
typedef _Float16 Halves __attribute__((vector_size(4)));

extern "C" void take(Shorts x, Shorts *out)
{
    *out = x;
}
extern "C" Shorts shorts(Shorts *from)
{
    return *from;
}
extern "C" Halves halves(Halves *from)
{
    return *from;
}
