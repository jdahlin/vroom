/* An x and a y that are computed alike are computed once, in two lanes.
 *
 * Why: a point's or a rectangle's coordinates come in pairs; one by one they cost twice the
 * arithmetic and twice the stores.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20
 * MATCH: midpoint: addps[^:]*mulps[^:]*movsd\t%xmm\d+, \(%rdi\)
 * NO-MATCH: midpoint: addss|mulss|movss|movaps
 * MATCH: scale: mulps[^:]*movsd
 * NO-MATCH: scale: mulss|movss|movaps
 * MATCH: bounds: minps[^:]*maxps
 * NO-MATCH: bounds: minss|maxss|movss
 */
struct Point {
    float x, y;
};
struct Rect {
    float left, top, right, bottom;
};

extern "C" void midpoint(Point &out, const Point &a, const Point &b)
{
    out = {(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f};
}

extern "C" void scale(Point &p, float s)
{
    p.x *= s;
    p.y *= s;
}

extern "C" void bounds(Rect &out, const Point *p)
{
    Rect r{p[0].x, p[0].y, p[0].x, p[0].y};

    for (int i = 1; i < 4; i++) {
        r.left = p[i].x < r.left ? p[i].x : r.left;
        r.top = p[i].y < r.top ? p[i].y : r.top;
        r.right = p[i].x > r.right ? p[i].x : r.right;
        r.bottom = p[i].y > r.bottom ? p[i].y : r.bottom;
    }
    out = r;
}
