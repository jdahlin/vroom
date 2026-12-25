/* A callee is weighed once it is optimized, as LLVM weighs it: one block and mostly vectors raise what
 * is inlined, and what is no instruction (another type of the same bits, a constant part of an
 * address) counts nothing.
 *
 * Why: the constructor of Skia's SkConicCoeff, 35 instructions of two-lane arithmetic, counted 86
 * and was called, its result written to memory and read back (conic-eval-pos0, 1.83 times clang's
 * cycles).  A callee half as long again, with a loop and no vectors, stays a call.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * WITHOUT: evaluate: call
 * WITH: weigh: call
 */
typedef float F2 __attribute__((vector_size(8)));
struct P {
    float x, y;
};
struct Conic {
    P p[3];
    float w;
};
static F2 from(const P &p) { return F2{p.x, p.y}; }
struct Coefficients {
    Coefficients(const Conic &c)
    {
        const F2 p0 = from(c.p[0]), p1 = from(c.p[1]), p2 = from(c.p[2]);
        const F2 ww = F2{c.w, c.w}, p1w = p1 * ww;
        nc = p0;
        na = p2 - (p1w + p1w) + p0;
        nb = (p1w - p0) + (p1w - p0);
        dc = F2{1, 1};
        db = (ww - dc) + (ww - dc);
        da = F2{0, 0} - db;
    }
    F2 na, nb, nc, da, db, dc;
};
extern "C" {
P evaluate(const Conic *c, float t)
{
    const Coefficients k(*c);
    const F2 tt = F2{t, t};
    const F2 r = ((k.na * tt + k.nb) * tt + k.nc) / ((k.da * tt + k.db) * tt + k.dc);
    return {r[0], r[1]};
}
void other_evaluate(P *to, const Conic *c, float t)
{
    const Coefficients k(*c);
    const F2 r = k.na * t + k.db;
    *to = {r[0], r[1]};
}
}
static int digest(const int *p, int n)
{
    int a = n, b = 7, c = p[0], d = p[1];
    for (int i = 0; i < n; i++) {
        a = (a ^ p[i]) * 31 + (b >> 3);
        b = (b ^ a) * 17 + (c >> 5);
        c = (c ^ b) * 13 + (d >> 7);
        d = (d ^ c) * 11 + (a >> 9);
        a += b & p[i + 1];
        b += c | p[i + 2];
        c -= d ^ p[i + 3];
        d -= a & p[i + 4];
        p[i] > a ? b++ : c++;
        a ^= (b << 4) + (c >> 6) + (d << 2);
        c ^= (a << 5) + (d >> 8) + (b << 1);
        d += (c ^ p[i + 5]) * 19;
    }
    return a ^ b ^ c ^ d;
}
extern "C" int weigh(const int *p, const int *q, int n) { return digest(p, n) + digest(q, n); }
