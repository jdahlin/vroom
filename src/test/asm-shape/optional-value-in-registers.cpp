/* What an optional holds stays in registers when only one path reads it.
 *
 * Why: the empty optional sets one byte of the value's place, which nothing reads, but whose width
 * kept the slot in memory: four stores and four loads for each SkRect::Bounds in Skia, and a wide
 * load of them waited for all four.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2
 * FLAGS: -std=c++20
 * MATCH: set: \tretq
 * NO-MATCH: set: %rsp|movb
 */
struct Rect {
    float l, t, r, b;
};
struct Maybe {
    union {
        char none;
        Rect value;
    };
    bool has;
    Maybe() : none(), has(false) {}
    Maybe(const Rect &r) : value(r), has(true) {}
};

static inline Maybe bounds(const float *p, int n)
{
    if (n < 1)
        return Rect{0, 0, 0, 0};
    float low = p[0], high = p[0], product = 0;
    for (int i = 1; i < n; i++) {
        product *= p[i];
        low = p[i] < low ? p[i] : low;
        high = p[i] > high ? p[i] : high;
    }
    if (product == 0)
        return Rect{low, p[1], high, p[2]};
    return {};
}

extern "C" void set(Rect *out, const float *p, int n)
{
    const Maybe found = bounds(p, n);
    if (found.has)
        *out = found.value;
    else
        *out = Rect{1, 1, 1, 1};
}
