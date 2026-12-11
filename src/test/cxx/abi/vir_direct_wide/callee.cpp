/* abi-vflags: -fvir-cxx=only */
#include "shared.h"

Int128 pick_i128(int which, Int128 a, long b, Int128 c, int d, Int128 e, int f,
               Int128 g, Int128 h)
{
    if (which == 0)
        return a;
    if (which == 1)
        return c;
    if (which == 2)
        return e;
    if (which == 3)
        return g;
    return h;
}

ld pick_ld(int which, ld a, double b, ld c, ld d, ld e, ld f, ld g, ld h, ld i,
           ld j)
{
    if (which == 0)
        return a;
    if (which == 1)
        return c;
    if (which == 2)
        return i;
    return j;
}

f16 pick_f16(int which, f16 a, f16 b, f16 c, f16 d, f16 e, f16 f, f16 g, f16 h,
             f16 i, f16 j)
{
    if (which == 0)
        return a;
    if (which == 1)
        return h;
    if (which == 2)
        return i;
    return j;
}

bf16 pick_bf16(int which, bf16 a, bf16 b)
{
    if (which)
        return b;
    return a;
}

void forward_all(const Int128 *i, const ld *l, const f16 *h)
{
    seen_i128(i[0], 7, i[1]);
    seen_ld(l[0], 8, l[1]);
    seen_f16(h[0], h[1]);
}

/* a returned half stored into an array leaves its neighbour alone */
void store_halves(f16 *two, f16 a)
{
    two[1] = a;
    two[0] = give_f16();
}

v4si add4(v4si a, v4si b, int s)
{
    v4si r = a + b * s;
    r += a;
    r <<= 1;
    return -r;
}

v4si less4(v4si a, v4si b)
{
    return (a < b) | (a == 3);
}

v2si mix2(v2si a, v2si b)
{
    v2si r = (a - b) / 2;
    r ^= ~a;
    return r % 100;
}
