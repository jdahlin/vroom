/* The x and the y that a loop over points carries are two lanes of one register.
 *
 * Why: the bounds of points are Skia's most used loop.  One by one they took two registers and
 * two instructions for each step, and a jump for each number that may be a NaN.
 *
 * The lanes are chosen with and, andn and or, in the unit of floats: with exclusive ors each round
 * waited for three operations behind the smaller one, and for the way to the integers' unit.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20 -fno-math-errno
 * MATCH: bounds: minps
 * MATCH: bounds: maxps
 * MATCH: bounds: mulps
 * MATCH: bounds: cmpps \$4
 * MATCH: bounds: andnps
 * NO-MATCH: bounds: \tpand\t
 * NO-MATCH: bounds: minss|maxss|mulss|unpcklps|shufpd|pshufd \$0
 * NO-MATCH: bounds: cmpps \$4[^:]*cmpps \$4[^:]*cmpps \$4
 */
struct Point {
    float x, y;
};
struct Rect {
    float left, top, right, bottom;
};

extern "C" float fminf(float, float);
extern "C" float fmaxf(float, float);

extern "C" void bounds(Rect &out, const Point *first, const Point *end)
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
    if (across == 0 && down == 0)
        out = {left, top, right, bottom};
}
