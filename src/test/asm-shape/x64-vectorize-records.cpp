/* A loop that reads or writes every field of an array's records takes whole vectors and shuffles them.
 *
 * Why: a load and an insert for each lane cost more than the lanes save, so such loops stayed scalar:
 * the speed suite's boxes, which counts the boxes that overlap one, took 1.2 times clang's cycles.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * MATCH: move: shufps\t\$136
 * MATCH: move: shufps\t\$221
 * MATCH: move: mulps
 * MATCH: hits: cmpps \$1
 * MATCH: hits: unpckhpd
 * MATCH: product: mulpd
 * MATCH: copied: mulps
 */
struct Point { float x, y; };
struct Box { float left, top, right, bottom; };
struct Complex { double re, im; };

extern "C" void move(Point *to, const Point *from, int n, float a, float b)
{
    for (int i = 0; i < n; i++) {
        const float x = from[i].x, y = from[i].y;
        to[i].x = x * a + b;
        to[i].y = y * b + a;
    }
}

/* (the front end copies a point in one access of 8 bytes) */
extern "C" void copied(Point *to, const Point *from, int n, float a, float b)
{
    for (int i = 0; i < n; i++) {
        const Point p = from[i];
        to[i] = {p.x * a + b, p.y * b + a};
    }
}

/* (as many range checks as there are records, not fields) */
extern "C" void product(Complex *to, const Complex *x, const Complex *y, int n)
{
    for (int i = 0; i < n; i++) {
        const double re = x[i].re * y[i].re - x[i].im * y[i].im;
        const double im = x[i].re * y[i].im + x[i].im * y[i].re;
        to[i].re = re;
        to[i].im = im;
    }
}

extern "C" unsigned long hits(const Box *all, const Box *one, int n)
{
    unsigned long count = 0;
    const Box a = *one;
    for (int i = 0; i < n; i++) {
        const Box b = all[i];
        const float left = a.left > b.left ? a.left : b.left;
        const float top = a.top > b.top ? a.top : b.top;
        const float right = a.right < b.right ? a.right : b.right;
        const float bottom = a.bottom < b.bottom ? a.bottom : b.bottom;
        count += left < right && top < bottom;
    }
    return count;
}
