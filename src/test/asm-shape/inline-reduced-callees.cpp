/* A C++ function is optimized before its callers inline it, the innermost first.
 *
 * Why: a caller copied its callees as the front end had built them, and optimized all of it again:
 * its largest functions stopped inlining at the size limit with calls of empty functions left
 * (simdjson's logger, tramp3d's accessors).  tramp3d took 378 G instructions to compile, 23 G now.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * NO-MATCH: run: call|jmp.*check
 */
struct Text {
    const char *data;
    unsigned long size;
};
template <int N> struct Check {
    static void check(Text t, int depth)
    {
        Check<N - 1>::check(t, depth + 1);
        Check<N - 1>::check({t.data + 1, t.size}, depth + 1);
        Check<N - 1>::check({t.data, t.size + 1}, depth + 1);
        Check<N - 1>::check(t, depth + 2);
    }
};
template <> struct Check<0> {
    static void check(Text, int) {}
};
extern "C" int run(const char *p, int n)
{
    Check<9>::check({p, 1}, 0);
    return n + 1;
}
