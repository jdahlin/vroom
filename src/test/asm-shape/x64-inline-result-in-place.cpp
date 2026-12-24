/* A function that builds its result where the caller wants it is inlined as any other, and the
 * object becomes values.
 *
 * Why: SkMaskBlurFilter keeps the bounds of its scan in the object `makeBlurScan` returns: with
 * the call left, each round read them from memory.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * WITHOUT: both: callq
 * WITHOUT: both: jmp
 * WITHOUT: nested: callq
 * TEXT: kept: callq\tmake_kept
 */
struct Scan {
    Scan(unsigned long w, long *a, long *b, long *c) : w(w), a(a), b(b), c(c) {}
    unsigned long w;
    long *a, *b, *c;
};

namespace
{
struct Plan {
    int first, second;
    Scan make(long *p) const
    {
        return Scan(first, p, p + first, p + first + second);
    }
};

struct Pair {
    Scan x, y;
};

Pair make_pair(const Plan &plan, long *p)
{
    return Pair{plan.make(p), plan.make(p + 9)};
}
} // namespace

extern "C" long both(const Plan &p, long *a, long *b)
{
    Scan x = p.make(a), y = p.make(b);
    return *x.b + *y.c + x.w;
}

extern "C" long nested(const Plan &p, long *a)
{
    Pair pair = make_pair(p, a);
    return *pair.x.c - *pair.y.b;
}

extern "C" [[gnu::noinline]] Scan make_kept(long *p)
{
    return Scan(3, p, p + 1, p + 2);
}

extern "C" long kept(long *p)
{
    Scan x = make_kept(p);
    return *x.b;
}
