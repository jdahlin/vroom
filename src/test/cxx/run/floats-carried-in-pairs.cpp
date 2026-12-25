/* Two floats that a loop carries round and computes alike: the values, with NaN and infinity in
   either of them, no round at all, and loops whose x and y are not alike. */
extern "C" float fminf(float, float);
extern "C" float fmaxf(float, float);

struct Point {
    float x, y;
};
struct Rect {
    float left, top, right, bottom;
};

[[gnu::noinline]] static bool bounds(Rect &out, const Point *first,
                                     const Point *end)
{
    float left = first->x, top = first->y, right = left, bottom = top;
    float across = 0, down = 0;

    for (const Point *at = first; at != end; at++) {
        const Point p = *at;
        left = fminf(p.x, left);
        top = fminf(p.y, top);
        right = fmaxf(p.x, right);
        bottom = fmaxf(p.y, bottom);
        across *= p.x;
        down *= p.y;
    }
    out = {left, top, right, bottom};
    return across == 0 && down == 0;
}

/* each step reads what the step before wrote */
[[gnu::noinline]] static Point smoothed(Point *p, int count)
{
    float x = 0, y = 0;

    for (int i = 0; i < count; i++) {
        x = (x + p[i].x) * 0.5f;
        y = (y + p[i].y) * 0.5f;
        p[i + 1].x += x;
        p[i + 1].y += y;
    }
    return {x, y};
}

/* x and y take turns */
[[gnu::noinline]] static Point turned(const Point *p, int count)
{
    float x = 1, y = 2;

    for (int i = 0; i < count; i++) {
        const float old = x;
        x = (y + p[i].x) * 0.5f;
        y = (old + p[i].y) * 0.5f;
    }
    return {x, y};
}

/* it ends by one of them */
[[gnu::noinline]] static Point until(const Point *p, float limit)
{
    float x = 0, y = 0;

    while (x < limit) {
        x += p->x * 2;
        y += p->y * 2;
        p++;
    }
    return {x, y};
}

/* y first, and each by its own factor */
[[gnu::noinline]] static Point scaled(const Point *p, int count, float up,
                                      float across)
{
    float y = 1, x = 2;

    for (int i = 0; i < count; i++) {
        y += p[i].y * up;
        x += p[i].x * across;
    }
    return {x, y};
}

static bool is(const Rect &r, float left, float top, float right, float bottom)
{
    return r.left == left && r.top == top && r.right == right &&
           r.bottom == bottom;
}

int main()
{
    const float nan = __builtin_nanf(""), inf = __builtin_inff();
    Rect r{};

    for (int count = 1; count < 6; count++) {
        const Point p[] = {{3, -1}, {-2, 8}, {9, 0}, {4, -4}, {5, 20}};
        const float left[] = {3, -2, -2, -2, -2}, top[] = {-1, -1, -1, -4, -4},
                    right[] = {3, 3, 9, 9, 9}, bottom[] = {-1, 8, 8, 8, 20};
        if (!bounds(r, p, p + count) ||
            !is(r, left[count - 1], top[count - 1], right[count - 1],
                bottom[count - 1]))
            return count;
    }
    const Point one{7, 8};
    if (!bounds(r, &one, &one) || !is(r, 7, 8, 7, 8))
        return 10;
    const Point holes[] = {{1, 2}, {nan, 5}, {-3, nan}, {2, 1}};
    if (bounds(r, holes, holes + 4) || !is(r, -3, 1, 2, 5))
        return 11;
    const Point first_hole[] = {{nan, 2}, {4, 5}, {6, 3}};
    if (bounds(r, first_hole, first_hole + 3) || !is(r, 4, 2, 6, 5))
        return 12;
    const Point far[] = {{1, 2}, {3, inf}, {0, 4}};
    if (bounds(r, far, far + 3) || !is(r, 0, 2, 3, inf))
        return 13;
    const Point wide[] = {{-inf, 2}, {3, 1}};
    if (bounds(r, wide, wide + 2) || !is(r, -inf, 1, 3, 2))
        return 14;

    Point line[5] = {{2, 4}, {2, 4}, {2, 4}, {2, 4}, {2, 4}};
    Point q = smoothed(line, 4);
    if (q.x != 4 || q.y != 8 || line[4].x != 6 || line[4].y != 12)
        return 20;
    const Point p[] = {{2, 4}, {6, 8}, {1, 3}, {5, 7}};
    q = turned(p, 3);
    if (q.x != 3 || q.y != 3.625f)
        return 21;
    q = until(p, 15);
    if (q.x != 16 || q.y != 24)
        return 22;
    q = scaled(p, 4, 2, 0.5f);
    if (q.x != 9 || q.y != 45)
        return 23;
    q = scaled(p, 0, 2, 0.5f);
    if (q.x != 2 || q.y != 1)
        return 24;
    return 0;
}
