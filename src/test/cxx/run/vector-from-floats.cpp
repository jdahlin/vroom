/* Vectors and points put together of floats, and taken apart again: loads side by side in any order
 * (vir/pass/lane-moves.cpp), four values joined by halves, one lane inserted at a time, and
 * classes of two floats passed whole and changed by half (vir/pass/slot-promotion.cpp). */
typedef float V __attribute__((vector_size(16)));
struct alignas(16) F4 { float v[4]; };
struct P { float x, y; };

static int failures;
[[gnu::noinline]] static void is(V v, float a, float b, float c, float d)
{
    failures += v[0] != a || v[1] != b || v[2] != c || v[3] != d;
}
[[gnu::noinline]] static V load(F4 f)
{
    V v;
    __builtin_memcpy(&v, &f, sizeof v);
    return v;
}
[[gnu::noinline]] static V swapped(const float *p) { return load({{p[2], p[3], p[0], p[1]}}); }
[[gnu::noinline]] static V in_place(const float *p)
{
    F4 t{{p[2], p[3], p[0], p[1]}};
    V v;
    __builtin_memcpy(&v, &t, sizeof v);
    return v;
}
[[gnu::noinline]] static V below(const float *p) { return V{p[-1], p[-2], p[-3], p[-4]}; }
[[gnu::noinline]] static V written(const float *p, float *q)
{
    float a = p[0], b = p[1];
    *q = 100;
    return V{a, b, p[2], p[3]};
}
[[gnu::noinline]] static V four(float a, float b, float c, float d) { return V{a, b, c, d}; }
[[gnu::noinline]] static V pairs(float a, float b) { return V{a, b, a, b}; }
[[gnu::noinline]] static V ends(float a) { return V{a, 0, 0, 1}; }
[[gnu::noinline]] static V low(float a) { return V{a, 0, 0, 0}; }
[[gnu::noinline]] static V set(V v, int, float a) { v[1] = a; v[3] = -a; return v; }
[[gnu::noinline]] static V each(V v, float a)
{
    V w = v, x = v, y = v, z = v;
    w[0] = a; x[1] = a; y[2] = a; z[3] = a;
    return w + x + y + z;
}
[[gnu::noinline]] static float sum(P p) { return p.x + 10 * p.y; }
[[gnu::noinline]] static P second(P p, float y) { P q = p; q.y = y; return q; }
[[gnu::noinline]] static P choose(P p, bool b) { if (b) p.x = 7; return p; }
[[gnu::noinline]] static float walk(P p, int n)
{
    float s = 0;
    for (int i = 0; i < n; i++) {
        s += sum(p);
        p.x += 1;
    }
    return s;
}

int main()
{
    float m[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    is(swapped(m), 3, 4, 1, 2);
    is(in_place(m + 1), 4, 5, 2, 3);
    is(below(m + 4), 4, 3, 2, 1);
    is(written(m, m + 2), 1, 2, 100, 4);
    is(written(m, m), 1, 2, 100, 4);
    is(four(1, 2, 3, 4), 1, 2, 3, 4);
    is(pairs(5, 6), 5, 6, 5, 6);
    is(ends(3), 3, 0, 0, 1);
    is(low(3), 3, 0, 0, 0);
    is(set(four(1, 2, 3, 4), 0, 9), 1, 9, 3, -9);
    is(each(four(1, 2, 3, 4), 0), 3, 6, 9, 12);
    failures += sum({1, 2}) != 21;
    failures += sum(second({1, 2}, 3)) != 31;
    failures += sum(choose({1, 2}, true)) != 27 || sum(choose({1, 2}, false)) != 21;
    failures += walk({1, 2}, 4) != 90;
    return failures;
}
