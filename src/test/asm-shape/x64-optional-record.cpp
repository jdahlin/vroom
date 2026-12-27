/* A record of ten pieces (four floats, two flags, padding, two words) returned in an optional.
 *
 * Why: the copy into the result was made of loads of 16 bytes behind the stores of the fields, which
 * wait until those reach the cache: it was split up to eight fields only.  An object copied on
 * told no fields, and the optional's empty member, a byte, then cut its first one in four.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * WITHOUT: direct: movups
 * NO-MATCH: direct: (movs[sd]|movups|movb)\t[^\n]*\(%rsp
 * NO-MATCH: through: movups\t[^,\n]*\(%rsp
 * NO-MATCH: through: movzbl\t[^,\n]*\(%rsp
 */
typedef unsigned long size_t;
struct Rectangle {
    float l, t, r, b;
};
struct Contour {
    Rectangle rectangle;
    bool closed;
    unsigned char direction;
    size_t points, verbs;
};
template <class T> struct Optional {
    union {
        char none;
        T value;
    };
    bool has;
    Optional() : none(), has(false) {}
    Optional(T &&t) : value(static_cast<T &&>(t)), has(true) {}
};
static inline Rectangle bounds(const float *p)
{
    Rectangle r;
    r.l = p[0], r.t = p[1], r.r = p[2], r.b = p[3];
    return r;
}
extern "C" {
Optional<Contour> direct(const float *p, bool c, size_t n)
{
    if (n < 4)
        return {};
    return Contour{{p[0], p[1], p[2], p[3]}, c, 1, n, n + 1};
}
Optional<Contour> through(const float *p, bool c, size_t n)
{
    if (n < 4)
        return {};
    Optional<Contour> o = Contour{bounds(p), c, 1, n, n + 1};
    if (c)
        return o;
    return {};
}
}
