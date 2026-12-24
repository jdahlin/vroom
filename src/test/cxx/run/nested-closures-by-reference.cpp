// What nested lambdas capture by reference, a vector class whose lanes are read through branches
// (vir/pass-table's promote-freed): corners that all three calls read, written once.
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
__attribute__((noinline)) void closure(Four *out, const Four *p, float limit)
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

static float lane(const Four &x, int i) { return x[i]; }
// the same, a lane at a time
static float expected(const Four *p, float limit, int lane_number)
{
    float c[3][4];
    for (int i = 0; i < 3; i++)
        for (int k = 0; k < 4; k++)
            c[i][k] = lane(p[i], k) * limit;
    const int order[3][3] = {{0, 1, 2}, {1, 2, 0}, {2, 0, 1}};
    float flip = 1;
    if (lane_number > 1)
        flip = -1;
    float part[3];
    for (int i = 0; i < 3; i++) {
        const float *a = c[order[i][0]];
        if (a[3] >= 0.5f) {
            part[i] = flip * (a[lane_number] * (1 / a[3]));
            continue;
        }
        float clipped[2];
        for (int j = 0; j < 2; j++) {
            const float *q = c[order[i][j + 1]];
            clipped[j] = 9;
            if (q[3] >= 0.5f)
                clipped[j] = flip * (q[lane_number] * (q[3] - a[3]) + a[lane_number]);
        }
        part[i] = clipped[0] + clipped[1];
    }
    return part[0] + (part[1] + part[2]);
}

int main()
{
    // (each corner in front of the plane or behind it; numbers that are exact)
    for (int m = 0; m < 8; m++) {
        Four p[3], out;
        for (int i = 0; i < 3; i++) {
            float w = 0.125f;
            if (m >> i & 1)
                w = 2;
            p[i] = {{static_cast<float>(i + 1), static_cast<float>(2 * i - 3)}, {static_cast<float>(5 - i), w}};
        }
        closure(&out, p, 2);
        for (int k = 0; k < 4; k++)
            if (lane(out, k) != expected(p, 2, k))
                return 1 + m;
    }
    return 0;
}
