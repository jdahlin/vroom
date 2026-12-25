/* Two floats computed alike and stored side by side: the values, where the operands and the
   result overlap, NaN in a smaller and a larger, and the sign of a zero. */
struct Point {
    float x, y;
};
struct Rect {
    float left, top, right, bottom;
};

[[gnu::noinline]] static void midpoint(Point &out, const Point &a,
                                       const Point &b)
{
    out = {(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f};
}

[[gnu::noinline]] static void scale(Point &p, float s)
{
    p.x *= s;
    p.y *= s;
}

/* the second pair is read behind the first store: out may be p + 1 */
[[gnu::noinline]] static void doubled(Point *out, const Point *p)
{
    out[0].x = p[0].x * 2 + 1;
    out[0].y = p[0].y * 2 + 1;
    out[1].x = p[1].x * 2 + 1;
    out[1].y = p[1].y * 2 + 1;
}

/* out.x may be in.y */
[[gnu::noinline]] static void one_by_one(float *out, const float *in)
{
    out[0] = in[0] * 3 + 1;
    out[1] = in[1] * 3 + 1;
}

[[gnu::noinline]] static void bounds(Rect &out, const Point *p)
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

[[gnu::noinline]] static Point turned(const Point &p, float sine, float cosine)
{
    return {p.x * cosine - p.y * sine, p.y * cosine + p.x * sine};
}

[[gnu::noinline]] static Point mirrored(const Point &p)
{
    return {-__builtin_fabsf(p.x), -__builtin_fabsf(p.y)};
}

[[gnu::noinline]] static void offset(Rect &r, float dx, float dy)
{
    r.left += dx;
    r.top += dy;
    r.right += dx;
    r.bottom += dy;
}

static bool is(const Point &p, float x, float y)
{
    return p.x == x && p.y == y;
}

int main()
{
    const float nan = __builtin_nanf("");
    Point a{1, 2}, b{5, 12}, c{};

    midpoint(c, a, b);
    if (!is(c, 3, 7))
        return 1;
    midpoint(a, a, b);
    if (!is(a, 3, 7))
        return 2;
    scale(b, 0.5f);
    if (!is(b, 2.5f, 6))
        return 3;

    Point row[3] = {{1, 2}, {3, 4}, {5, 6}};
    doubled(row + 1, row);
    if (!is(row[0], 1, 2) || !is(row[1], 3, 5) || !is(row[2], 7, 11))
        return 4;
    float line[3] = {1, 2, 3};
    one_by_one(line + 1, line);
    if (line[1] != 4 || line[2] != 13)
        return 5;

    const Point four[4] = {{3, -1}, {-2, 8}, {9, 0}, {4, 4}};
    Rect r{};
    bounds(r, four);
    if (r.left != -2 || r.top != -1 || r.right != 9 || r.bottom != 8)
        return 6;
    /* a comparison with NaN is false: what was there stays */
    const Point holes[4] = {{3, nan}, {nan, 8}, {1, 0}, {nan, 4}};
    bounds(r, holes);
    if (r.left != 1 || r.right != 3 || r.top == r.top || r.bottom == r.bottom)
        return 7;
    const Point zeros[4] = {{0.0f, -0.0f}, {-0.0f, 0.0f}, {0, 0}, {0, 0}};
    bounds(r, zeros);
    if (__builtin_signbit(r.left) || !__builtin_signbit(r.top) ||
        __builtin_signbit(r.right) || !__builtin_signbit(r.bottom))
        return 8;

    if (!is(turned({2, 3}, 1, 0), -3, 2) || !is(turned({2, 3}, 0, 1), 2, 3))
        return 9;
    c = mirrored({0.0f, -4});
    if (!is(c, 0, -4) || !__builtin_signbit(c.x))
        return 10;
    r = {1, 2, 3, 4};
    offset(r, 10, 20);
    if (r.left != 11 || r.top != 22 || r.right != 13 || r.bottom != 24)
        return 11;
    return 0;
}
