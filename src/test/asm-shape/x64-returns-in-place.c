/* The usual way out of a function takes its frame back itself; it does not jump to another's `popq`s and `retq`.
 *
 * Why: one epilogue stood at the end, and each other return was a jump to it, 5% of the taken jumps of CPython's json
 * (0.3% with gcc).  A way that is seldom taken stands behind the rest and keeps the jump, as do -O1 and the levels for
 * size (x64-returns-share-epilogue.c).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2 -O3
 * COUNT: find: ^\tretq: 2
 * COUNT: aligned: ^\tretq: 1
 */
int work(int, int), other(int), all(int *);
int find(int a, int b, int c)
{
    int r = work(a, b);

    if (r == c)
        return other(r) + a;
    r += work(r, c);
    if (r == a)
        return other(b) + c;
    return work(r, a) + b;
}
/* a frame that is more than what was pushed: its epilogue is longer */
int aligned(int a, int b, int c)
{
    _Alignas(64) int v[16] = {a, b, c};
    int r = all(v);

    if (r == c)
        return other(r) + a;
    r += work(r, c);
    if (r == a)
        return other(b) + c;
    return work(r, v[1]) + b;
}
