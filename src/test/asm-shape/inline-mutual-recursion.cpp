/* Two functions that call each other are not copied into each other over and over.
 * Why: V8's reducers lower an operation by emitting others through the same stack of reducers, with the kind of the
 * operation a constant in each call, so that every copy was judged small.  A wrapper of 56 instructions held 434 copies,
 * up to the size where a caller stops growing: 196 such functions were 28 MB of d8.
 * TARGET: x86_64-linux-gnu
 * FLAGS: -std=c++20 -fno-exceptions
 * LEVEL: -O2 -O3
 * COUNT: _Z4wrapR5Graphi: ^\s*(call|bl|jmp|b)\w*\s.*(emit|lower): 1..8
 */
struct Graph {
    int *end;
    int *limit;
    int depth;
};
void grow(Graph &g);
inline int lower(Graph &g, int kind, int x);
inline int emit(Graph &g, int kind, int x)
{
    switch (kind) {
    case 0:
        if (g.end == g.limit)
            grow(g);
        *g.end++ = x;
        return g.depth;
    case 1:
        return lower(g, 2, x + 1) + lower(g, 3, x) + lower(g, 4, x - 1);
    case 2:
        *g.end++ = x;
        return lower(g, 3, x * 3) ^ lower(g, 4, x + 7);
    case 3:
        *g.end++ = x + 1;
        return lower(g, 4, x * 5) + lower(g, 1, x - 9);
    case 4:
        *g.end++ = x + 2;
        return lower(g, 1, x * 7) - lower(g, 2, x - 5);
    default:
        for (int i = 0; i < x; i++) {
            if (g.end == g.limit)
                grow(g);
            *g.end++ = i * x;
        }
        return lower(g, kind - 1, x);
    }
}
inline int lower(Graph &g, int kind, int x)
{
    switch (kind) {
    case 0:
        if (g.end == g.limit)
            grow(g);
        *g.end++ = x;
        return g.depth;
    case 1:
        return emit(g, 2, x + 1) + emit(g, 3, x) + emit(g, 4, x - 1);
    case 2:
        *g.end++ = x;
        return emit(g, 3, x * 3) ^ emit(g, 4, x + 7);
    case 3:
        *g.end++ = x + 1;
        return emit(g, 4, x * 5) + emit(g, 1, x - 9);
    case 4:
        *g.end++ = x + 2;
        return emit(g, 1, x * 7) - emit(g, 2, x - 5);
    default:
        for (int i = 0; i < x; i++) {
            if (g.end == g.limit)
                grow(g);
            *g.end++ = i * x;
        }
        return emit(g, kind - 1, x);
    }
}
int wrap(Graph &g, int x)
{
    return lower(g, 1, x) + 1;
}
