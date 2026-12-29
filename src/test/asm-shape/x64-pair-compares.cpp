/* Two chained float compares are one of two lanes and one branch.
 *
 * Why: whether two rectangles overlap is a coin toss in a search of a tree of them, and each of
 * the two branches is guessed by itself (Skia's SkRTree::search took 2.6 times clang's cycles).  An
 * 8-byte load clears the upper lanes by itself, and the compare is made in place.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20 -fno-vectorize
 * MATCH: overlap: \tmaxps\t
 * MATCH: overlap: \tminps\t
 * MATCH: overlap: \tcmpps \$1, %xmm\d+, %xmm\d+
 * NO-MATCH: overlap: ucomiss|unpcklpd|movq\t%xmm\d+, %xmm|xmm14|\tj
 * MATCH: apart: \tcmpps \$2, %xmm\d+, %xmm\d+
 * NO-MATCH: apart: ucomiss
 *
 * One rectangle against many: it is loaded in front of the loop, as pairs too.
 *
 * MATCH: overlapping: \tcmpps \$1, %xmm\d+, %xmm\d+
 * NO-MATCH: overlapping: ucomiss|movss|unpcklpd|unpcklps
 */
struct Rect {
    float l, t, r, b;
};

static float larger(float a, float b)
{
    return a < b ? b : a;
}
static float smaller(float a, float b)
{
    return b < a ? b : a;
}

extern "C" bool overlap(const Rect &x, const Rect &y)
{
    const float l = larger(x.l, y.l), r = smaller(x.r, y.r),
                t = larger(x.t, y.t), b = smaller(x.b, y.b);
    return l < r && t < b;
}

void meet();

extern "C" void apart(const Rect &x, const Rect &y)
{
    const float l = larger(x.l, y.l), r = smaller(x.r, y.r),
                t = larger(x.t, y.t), b = smaller(x.b, y.b);
    if (r <= l || b <= t)
        return;
    meet();
}

extern "C" int overlapping(const Rect *all)
{
    int count = 0;
    for (int i = 0; i < 2048; i++)
        count += overlap(all[0], all[i]);
    return count;
}
