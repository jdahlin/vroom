/* Two floats of a local that are read as a whole and by half, beside a byte that only some paths store
   and none reads (slot-halves behind unread-stores: in C, where functions are not optimized before
   they are inlined, the byte is still there when slot-halves comes by first). */
struct point {
    float x, y;
};
struct maybe {
    union {
        char none;
        struct point point;
        double aligned;
    } u;
    int has;
};

__attribute__((noinline)) static struct point turned(struct point p)
{
    struct point q = {p.y, p.x + 1};
    return q;
}

__attribute__((noinline)) static struct point walked(int way, const float *in)
{
    struct maybe m;
    struct point sum = {0, 0};
    m.u.none = 0;
    m.has = 0;
    if (way & 1) {
        struct point p = {in[way], in[way + 1]};
        m.u.point = p;
        m.has = 1;
    }
    if (m.has) {
        for (int i = 0; i < way; i++) {
            m.u.point = turned(m.u.point);
            m.u.point.x += 2;
            sum.x += m.u.point.x;
            sum.y += m.u.point.y;
        }
    }
    return sum;
}

int main(void)
{
    static const float in[] = {1, 2, 3, 4, 5, 6, 7};
    static const float x[] = {0, 5, 0, 24, 0, 57}, y[] = {0, 3, 0, 21, 0, 53};
    for (int way = 0; way < 6; way++) {
        struct point p = walked(way, in);
        if (p.x != x[way] || p.y != y[way])
            return way + 1;
    }
    return 0;
}
