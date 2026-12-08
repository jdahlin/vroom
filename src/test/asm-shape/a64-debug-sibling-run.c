/* -g: a variable's value up to a sibling call has its location list entry.
 *
 * Why: the call jumps and the ret after it is not lowered, so the run's end had no mark and
 * the whole run (k = 88, bytes 17, 216, 0, 159) was dropped (PLAN-debuginfo D5d).
 *
 * TARGET: aarch64-linux-gnu
 * FLAGS: -g
 * MATCH: f: \.byte\t4, 17, 216, 0, 159
 */
int g(int);
int f(int x)
{
    int k = 77;
    g(x);
    k = 88;
    return g(x);
}
