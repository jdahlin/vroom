/* Two choices of references are two compares, each next to its csel: no compare's answer is a number that is
 * compared again, and no choice extends its words one by one.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * NO-MATCH: _Z7clampediii: cset|csinc|\tmov\t
 * MATCH: _Z7clampediii: \tsubs\t.*\n\tcsel\t.*\n\tsubs\t.*\n\tcsel\t
 */
template <class T> const T &clamp(const T &x, const T &low, const T &high)
{
    return x < low ? low : high < x ? high : x;
}
int clamped(int x, int low, int high)
{
    return clamp(x, low, high);
}
