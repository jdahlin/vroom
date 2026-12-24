/* A function is inlined by its size once it is optimized, not as the front end built it.
 *
 * Why: a small vector class is made of constructors, operators and unions of halves, so
 * Skia's sort_as_rect (four instructions of min and max) counted a hundred, stayed a call that
 * stored its argument and loaded its result, and cost SkMatrix::mapRect ten times clang's cycles.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * NO-MATCH: calls_small: callq
 * MATCH: calls_large: callq
 * MATCH: calls_noinline: jmp\s+_ZL7refused
 * NO-MATCH: calls_nested: callq
 */
struct Pair {
    float x, y;
    Pair(float a, float b) : x(a), y(b) {}
    float at(int i) const { return i ? y : x; }
};
struct Quad {
    Pair low, high;
    Quad(Pair a, Pair b) : low(a), high(b) {}
    Quad(float a, float b, float c, float d) : low(a, b), high(c, d) {}
    float at(int i) const { return i < 2 ? low.at(i) : high.at(i - 2); }
};
inline Pair operator+(const Pair &a, const Pair &b)
{
    return {a.x + b.x, a.y + b.y};
}
inline Quad operator+(const Quad &a, const Quad &b)
{
    return {a.low + b.low, a.high + b.high};
}

/* two additions, made of twenty calls */
static float small(const Quad &q)
{
    Quad turned(q.at(2), q.at(3), q.at(0), q.at(1));
    Quad sum = q + turned;
    Quad again(sum.at(0), sum.at(1), sum.at(0), sum.at(1));
    return again.at(2) + again.at(1);
}

/* what it does is long, however it is written */
static int large(int *p, int k)
{
    int s = 0;
#define STEP(i) s = (s ^ p[i]) * (p[i + 1] + k), p[i] = s >> (i & 7), s += p[i + 2] / (k + i);
    STEP(0) STEP(1) STEP(2) STEP(3) STEP(4) STEP(5) STEP(6) STEP(7) STEP(8) STEP(9)
    STEP(10) STEP(11) STEP(12) STEP(13) STEP(14) STEP(15) STEP(16) STEP(17) STEP(18) STEP(19)
    return s;
}

[[gnu::noinline]] static float refused(const Quad &q)
{
    return (q + q).at(1);
}

static float nested(const Quad &q)
{
    return small(q + q) + small(q);
}

extern "C" {
float calls_small(const Quad *q, const Quad *r)
{
    return small(*q) - small(*r);
}
int calls_large(int *p, int *q, int k)
{
    return large(p, k) + large(q, k);
}
float calls_noinline(const Quad *q)
{
    return refused(*q);
}
float calls_nested(const Quad *q, const Quad *r)
{
    return nested(*q) - nested(*r);
}
}
