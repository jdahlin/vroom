/* Two selects on one compare read its flags both, and a value stored between does not end them: no
 * setcc, movzbl and test for the second.
 *
 * Why: the binary search of SkContourMeasure::distanceToSegment (Skia's makedash_*), and 57% more
 * code than clang all over: each such choice was three instructions more.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * WITHOUT: search: set\w*
 * WITHOUT: search: movzbl
 * NO-MATCH: search: ucomiss(.|\n)*test\w
 * MATCH: search: ucomiss	[^\n]*\n	cmov\w+	[^\n]*\n	cmov
 * MATCH: kept: setl
 * WITHOUT: kept: test\w*
 */
extern "C" {
/* (one step: in the loop of a search each load waits for the choice before, and it is a branch) */
unsigned search(const float *a, unsigned low, unsigned high, float key)
{
    const unsigned middle = (low + high) >> 1;
    if (a[middle] < key)
        low = middle + 1;
    else
        high = middle;
    return low ^ high;
}
long kept(long x, long y, long *o, long p, long q, long r)
{
    const bool c = x < y;
    *o = c;
    return (c ? p : q) + (c ? q : r);
}
}
