/* Selects in a row read the flags of the one compare in front of them, and a binary search is made of them.
 *
 * Why: the compare was a cset and then a cmp with 0 as soon as two selects read it, and the search a branch that is
 * mispredicted every other time (index.cpp's MarkovChain: four times clang's time).
 *
 * TARGET: aarch64-linux-gnu
 * FLAGS: -ffreestanding
 * LEVEL: -O1 -O2 -O3
 * MATCH: find: \tcsel[^\n]*\n\s*csel
 * NO-MATCH: find: cset
 */
unsigned find(const double *row, unsigned n, double u)
{
    unsigned lo = 0, hi = n - 1;
    while (lo < hi) {
        unsigned mid = lo + ((hi - lo) >> 1);
        if (row[mid] < u)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo;
}
