/* Two floats of a local that are read as a whole and by half, beside a byte that only some paths
   store and none reads (slot-halves behind unread-stores): each reader finds what was stored. */
extern "C" int printf(const char *, ...);
struct Point {
    float x, y;
};
struct alignas(8) Maybe {
    union {
        char none;
        Point point;
    };
    bool has;
};

[[gnu::noinline]] static Point turned(Point p) { return Point{p.y, p.x + 1}; }

[[gnu::noinline]] static Point walked(int way, const float *in)
{
    Maybe m;
    m.none = 0;
    m.has = false;
    if (way & 1) {
        m.point = Point{in[way], in[way + 1]};
        m.has = true;
    }
    Point sum{0, 0};
    if (m.has) {
        for (int i = 0; i < way; i++) {
            m.point = turned(m.point);
            m.point.x += 2;
            sum.x += m.point.x;
            sum.y += m.point.y;
        }
    }
    return sum;
}

int main()
{
    const float in[] = {1, 2, 3, 4, 5, 6, 7};
    for (int way = 0; way < 6; way++) {
        const Point p = walked(way, in);
        printf("%g %g\n", static_cast<double>(p.x), static_cast<double>(p.y));
    }
}
