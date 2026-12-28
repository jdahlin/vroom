/* A function too large to inline is inlined where it works on the caller's variable by address.
 *
 * Why: the loads and stores through the pointer go with the copy, which its size alone does not
 * say: a running total kept by reference was loaded and stored on each step, and the loop around
 * it called (Adobe's loop_unroll, 1.7 times clang's instructions).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * NO-MATCH: local: call
 * MATCH: global: call
 */
template <int N> struct Body {
    static inline void work(double &total, const double *p)
    {
        Body<N - 1>::work(total, p);
        total += (p[N] + 1.5) * 2.5;
    }
};
template <> struct Body<0> {
    static inline void work(double &total, const double *p) { total += p[0]; }
};
extern double shared;
extern "C" double local(const double *p)
{
    double total = 0;
    Body<24>::work(total, p);
    Body<24>::work(total, p + 100);
    return total;
}
extern "C" void global(const double *p)
{
    Body<24>::work(shared, p);
    Body<24>::work(shared, p + 100);
}
