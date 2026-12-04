/* Homogeneous floating-point aggregates (AAPCS64): one to four floats or
 * doubles in consecutive v registers, as arguments and results; an HFA that no
 * longer fits in the eight v registers goes on the stack whole, and the
 * registers left over are not used for later ones. */
#define NOINLINE __attribute__((noinline))

struct f1 {
    float a;
};
struct f3 {
    float a, b, c;
};
struct d2 {
    double x, y;
};
struct d4 {
    double v[4];
};
struct f4 {
    float v[4];
};

static NOINLINE struct f3 make_f3(float x)
{
    struct f3 r = {x, x + 1, x + 2};
    return r;
}

static NOINLINE struct d4 make_d4(double x)
{
    struct d4 r = {{x, x * 2, x * 3, x * 4}};
    return r;
}

static NOINLINE struct d2 add_d2(struct d2 p, struct d2 q)
{
    struct d2 r = {p.x + q.x, p.y + q.y};
    return r;
}

/* a v0-v2, b v3-v6, c v7, d no longer fits (v7 is taken): the stack, and so
 * does e, after it; k in x0 */
static NOINLINE double spread(struct f3 a, struct d4 b, struct f1 c,
                              struct d2 d, long k, struct f4 e, double z)
{
    return a.a + a.c + b.v[0] + b.v[3] + c.a + d.x + d.y + k + e.v[0] +
           e.v[3] + z;
}

static NOINLINE struct f4 forward_f4(struct f4 e)
{
    e.v[1] += 10;
    return e;
}

int main(void)
{
    struct f3 a = make_f3(1);
    struct d4 b = make_d4(2);
    struct f1 c = {7};
    struct d2 d = {1.5, 2.5};
    struct f4 e = {{1, 2, 3, 4}};

    if (a.a != 1 || a.c != 3 || b.v[0] != 2 || b.v[3] != 8)
        return 1;
    struct d2 s = add_d2(d, d);
    if (s.x != 3 || s.y != 5)
        return 2;
    if (spread(a, b, c, d, 100, e, 0.5) !=
        1 + 3 + 2 + 8 + 7 + 1.5 + 2.5 + 100 + 1 + 4 + 0.5)
        return 3;
    struct f4 g = forward_f4(e);
    if (g.v[0] != 1 || g.v[1] != 12 || g.v[3] != 4 || e.v[1] != 2)
        return 4;
    return 0;
}
