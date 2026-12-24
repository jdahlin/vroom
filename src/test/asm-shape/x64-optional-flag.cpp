/* The engaged flag of an optional returned by an inlined function is a value: each return goes
 * straight to where the flag sends it, and nothing is kept on the stack.
 *
 * Why: the empty member shares its byte with the payload, and one field that stays in memory kept
 * all of the object there (SkPathPriv::IsRectContour, inlined trivial_rect: path_isrect_trivial,
 * twice clang's cycles).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * NO-MATCH: area: \(%rsp
 * NO-MATCH: area: test[lb]
 */
struct Size { double w, h; };
struct OptionalSize {
    union { char none; Size size; };
    bool has;
    OptionalSize() : none(0), has(false) {}
    OptionalSize(const Size &s) : size(s), has(true) {}
};
static inline OptionalSize parse(const double *p, long n)
{
    if (n < 2)
        return {};
    if (p[0] < p[1])
        return {};
    return Size{p[0], p[1] + p[0]};
}
extern "C" double area(const double *p, long n)
{
    if (auto s = parse(p, n); s.has)
        return s.size.w * s.size.h;
    return p[2];
}
