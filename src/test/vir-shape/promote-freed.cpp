// promote-freed: what nested lambdas capture by reference is values.
// Why: the outer lambda holds `flip`'s address, the inner one `p0`'s, and the class reads a lane
// through branches, so the closures are read behind joins and only promotion takes them.  Each
// round of it frees what the closures of that level pointed to, and there were two: the corners
// stayed in the frame, stored as halves and read whole, a wait for the cache each time (Skia's
// SkMatrixPriv::MapRect with a perspective, 3.6 times clang's cycles).
// ROW: promote-freed
// TARGETS: x86_64
// LEVEL: -O1
// STAGE: cold-blocks
// CHECK-NOT: closure: slot $
struct Two {
    float a, b;
    float operator[](int i) const { return i < 1 ? a : b; }
};
struct alignas(16) Four {
    Two lo, hi;
    float operator[](int i) const { return i < 2 ? lo[i] : hi[i - 2]; }
};
typedef float V __attribute__((vector_size(16)));
static inline V vector(const Four &x) { V v; __builtin_memcpy(&v, &x, 16); return v; }
static inline Four four(V v) { Four x; __builtin_memcpy(&x, &v, 16); return x; }
static inline Four times(const Four &x, const Four &y) { return four(vector(x) * vector(y)); }
static inline Four plus(const Four &x, const Four &y) { return four(vector(x) + vector(y)); }
static inline Four all(float x) { return {{x, x}, {x, x}}; }
extern "C" void closure(Four *out, const Four *p, float limit)
{
    Four tl = times(p[0], all(limit)), tr = times(p[1], all(limit)), bl = times(p[2], all(limit));
    const Four flip{{1, 1}, {-1, -1}};
    auto project = [&flip](const Four &p0, const Four &p1, const Four &p2) {
        float w0 = p0[3];
        if (w0 >= 0.5f)
            return times(flip, times(p0, all(1 / w0)));
        auto clip = [&](const Four &q) {
            float w = q[3];
            if (w >= 0.5f)
                return times(flip, plus(times(q, all(w - w0)), p0));
            return all(9);
        };
        return plus(clip(p1), clip(p2));
    };
    *out = plus(project(tl, tr, bl), plus(project(tr, bl, tl), project(bl, tl, tr)));
}
