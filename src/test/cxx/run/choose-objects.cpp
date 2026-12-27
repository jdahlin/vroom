/* One of two objects chosen by a condition: fields read from it, copied from it, and written
   between; selects in a row on one condition, whose registers are each other's operands. */
extern "C" int printf(const char *, ...);
typedef float V __attribute__((vector_size(16)));
struct Point { float x, y; };
struct Rectangle { float l, t, r, b; };
struct Mixed { double d; int i; char c; };
struct Large { double v[6]; };

[[gnu::noinline]] Point point(int n, Point a, Point b) { return n > 3 ? a : b; }
[[gnu::noinline]] Rectangle rectangle(int n, Rectangle a, Rectangle b) { return n > 3 ? a : b; }
[[gnu::noinline]] Mixed mixed(int n, Mixed a, Mixed b) { return n > 3 ? a : b; }
[[gnu::noinline]] Large large(int n, Large a, Large b) { return n > 3 ? a : b; }
[[gnu::noinline]] void store_one(Rectangle *to, int n, Rectangle a, Rectangle b) { *to = n > 3 ? a : b; }
/* the destination is one of the sources' own */
[[gnu::noinline]] void in_place(Rectangle *a, const Rectangle *b, bool c)
{
    Rectangle t = *b;
    *a = c ? t : *a;
}
/* written between the choice and the read */
[[gnu::noinline]] float written(int n, Rectangle a, Rectangle b, float k)
{
    Rectangle &r = n > 3 ? a : b;
    a.t = k;
    r.b += k;
    return r.t + r.b * 10 + a.b * 100 + b.b * 1000;
}
/* a pointer to one of them is stored: the write through it is seen */
[[gnu::noinline]] float escaped(int n, Rectangle a, Rectangle b, Rectangle **out)
{
    const Rectangle &r = n > 3 ? a : b;
    *out = &a;
    (*out)->r = 50;
    const float result = r.r;
    *out = nullptr;
    return result;
}
[[gnu::noinline]] void swap_if(bool c, double *p)
{
    double a = p[0], b = p[1];
    const double x = c ? b : a, y = c ? a : b;
    p[0] = x, p[1] = y;
}
[[gnu::noinline]] void turn_if(bool c, V *p)
{
    V a = p[0], b = p[1], d = p[2];
    const V x = c ? b : a, y = c ? d : b, z = c ? a : d;
    p[0] = x, p[1] = y, p[2] = z;
}
/* one choice is the next one's operand */
[[gnu::noinline]] double chain(int n, double a, double b, double d)
{
    const double x = n > 3 ? a : b, y = n > 3 ? d : x, z = n > 3 ? x : y;
    return x + 10 * y + 100 * z + 1000 * a + 10000 * b;
}
[[gnu::noinline]] double by_floats(double a, double b, double c, double d)
{
    return (a < b ? c : d) * 10 + (a < b ? d : c) + (a < b ? 100 : 200);
}
/* the condition is read once more behind them */
[[gnu::noinline]] double and_value(int n, double a, double b, double c, double d)
{
    const bool k = n > 3;
    return (k ? a : b) - (k ? c : d) + k * 1000;
}
[[gnu::noinline]] V nine(int n, const V *p)
{
    const bool k = n > 3;
    V s = k ? p[0] : p[1];
    const V a = k ? p[2] : p[3], b = k ? p[4] : p[5], c = k ? p[6] : p[7], d = k ? p[1] : p[2],
            e = k ? p[3] : p[4], f = k ? p[5] : p[6], g = k ? p[7] : p[0], h = k ? p[2] : p[0],
            i = k ? p[6] : p[1];
    return s - a * b + c - d * e + f - g * h + i;
}
void show(Rectangle r) { printf("%g %g %g %g|", (double)r.l, (double)r.t, (double)r.r, (double)r.b); }

int main()
{
    const Rectangle a = {1, 2, 3, 4}, b = {5, 6, 7, 8};
    V many[8];
    for (int i = 0; i < 8; i++)
        many[i] = V{float(i), float(i * 2), 3, float(i - 4)};
    for (int n = 3; n < 5; n++) {
        const Point p = point(n, {1, 2}, {3, 4});
        printf("%g %g|", (double)p.x, (double)p.y);
        show(rectangle(n, a, b));
        const Mixed m = mixed(n, {1.5, 2, 'a'}, {2.5, 3, 'b'});
        printf("%g %d %c|", m.d, m.i, m.c);
        const Large l = large(n, {{1, 2, 3, 4, 5, 6}}, {{7, 8, 9, 10, 11, 12}});
        printf("%g %g|", l.v[0], l.v[5]);
        Rectangle to;
        store_one(&to, n, a, b);
        show(to);
        to = a;
        in_place(&to, &b, n > 3);
        show(to);
        Rectangle *kept;
        printf("%g %g|", (double)written(n, a, b, 9), (double)escaped(n, a, b, &kept));
        double d[2] = {1, 2};
        swap_if(n > 3, d);
        V t[3] = {many[1], many[2], many[3]};
        turn_if(n > 3, t);
        printf("%g %g|%g %g %g|", d[0], d[1], (double)t[0][0], (double)t[1][0], (double)t[2][0]);
        const V s = nine(n, many);
        printf("%g|%g|%g %g %g %g\n", chain(n, 1, 2, 3), and_value(n, 1, 2, 3, 5), (double)s[0],
               (double)s[1], (double)s[2], (double)s[3]);
    }
    const double nan = __builtin_nan("");
    printf("%g %g %g\n", by_floats(1, 2, 3, 4), by_floats(2, 1, 3, 4), by_floats(nan, 1, 3, 4));
}
