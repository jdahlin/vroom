// Of the `speed` suite: two-dimensional geometry on pairs of floats, as a graphics library does it: points moved by a
// transform, the bounds of each shape, and a search for the boxes that overlap.
#include <cmath>
#include <cstdio>
#include <cstdlib>

struct Point {
    float x, y;
};

struct Box {
    float left, top, right, bottom;
};

struct Transform {
    float scale_x, scale_y, move_x, move_y;
    Point map(Point p) const
    {
        return {p.x * scale_x + move_x, p.y * scale_y + move_y};
    }
};

constexpr int SHAPES = 400, CORNERS = 24;

static Point points[SHAPES * CORNERS], moved[SHAPES * CORNERS];
static Box boxes[SHAPES];

static Box bounds(const Point *p, int count)
{
    float left = p[0].x, top = p[0].y, right = left, bottom = top;
    for (int i = 1; i < count; i++) {
        left = fminf(left, p[i].x);
        top = fminf(top, p[i].y);
        right = fmaxf(right, p[i].x);
        bottom = fmaxf(bottom, p[i].y);
    }
    return {left, top, right, bottom};
}

static bool overlaps(const Box &a, const Box &b)
{
    float left = a.left > b.left ? a.left : b.left;
    float top = a.top > b.top ? a.top : b.top;
    float right = a.right < b.right ? a.right : b.right;
    float bottom = a.bottom < b.bottom ? a.bottom : b.bottom;
    return left < right && top < bottom;
}

/* the points of a walk that turns back at the walls of a box */
static Point walk(Point at, Point step, int rounds)
{
    for (int i = 0; i < rounds; i++) {
        Point next = {at.x + step.x, at.y + step.y};
        if (next.x < 0 || next.x > 64)
            step.x = -step.x;
        if (next.y < 0 || next.y > 64)
            step.y = -step.y;
        at.x += step.x;
        at.y += step.y;
    }
    return at;
}

int main(int argc, char **argv)
{
    if (argc != 2)
        return 2;
    int rounds = atoi(argv[1]);
    unsigned seed = 1;
    auto random = [&seed](int limit) {
        seed = seed * 1103515245u + 12345u;
        return static_cast<float>((seed >> 8) % static_cast<unsigned>(limit)) / 8;
    };
    for (int s = 0; s < SHAPES; s++) {
        Point center = {random(8000), random(8000)};
        for (int i = 0; i < CORNERS; i++)
            points[s * CORNERS + i] = {center.x + random(300), center.y + random(300)};
    }
    unsigned long hits = 0;
    Point end = {1, 2};
    for (int round = 0; round < rounds; round++) {
        float r = static_cast<float>(round % 16);
        Transform t = {1 + r / 16, 1 - r / 32, r, -r};
        for (int i = 0; i < SHAPES * CORNERS; i++)
            moved[i] = t.map(points[i]);
        for (int s = 0; s < SHAPES; s++)
            boxes[s] = bounds(moved + s * CORNERS, CORNERS);
        for (int a = 0; a < SHAPES; a += 4)
            for (int b = 0; b < SHAPES; b++)
                hits += overlaps(boxes[a], boxes[b]);
        end = walk(end, {0.5f, 0.25f}, 1000);
    }
    printf("%lu %g %g\n", hits, static_cast<double>(end.x), static_cast<double>(end.y));
    return 0;
}
