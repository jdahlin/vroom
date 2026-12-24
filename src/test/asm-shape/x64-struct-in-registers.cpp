/* A struct of a pointer, an int and a bool is returned in rax and rdx, made of its members in
 * registers: not stored member by member and loaded as eight bytes.
 *
 * Why: the load waits until both stores reach the cache.  SkPathEdgeIter::next returned its
 * Result so (Skia's pathiter_edge, 1.84 times clang's cycles; pathiter_pathiter 2.56).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * NO-MATCH: next: \(%rsp
 * WITH: next: shlq
 * NO-MATCH: either: \(%rsp
 * NO-MATCH: mixed: \(%rsp
 */
struct Point { float x, y; };
struct Result { const Point *points; int edge; bool closed; };
struct Mixed { short a; char b; int c; };
extern "C" Result next(const Point *p, int edge, bool closed)
{
    return {p + edge, edge, closed};
}
extern "C" Result either(const Point *p, int edge, bool closed)
{
    Result r;
    if (closed) {
        r.points = p; r.edge = 3; r.closed = true;
        return r;
    }
    r.points = p + 1; r.edge = edge; r.closed = false;
    return r;
}
extern "C" Mixed mixed(int a, int b, int c) { return {(short)a, (char)b, c}; }
