/* std::min and std::max hand on a reference, and the load through it is the choice of the two values
 * the compare read: a minss or a cmov of values, not a cmov of addresses and another load.
 *
 * Why: SkRect::makeSorted (Skia's drawRect and drawOval) made four addresses and loaded each again.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * WITHOUT: sorted: cmov\w*
 * WITHOUT: sorted: leaq
 * WITH: sorted: minss
 * WITH: sorted: maxss
 * WITHOUT: least: leaq
 * WITH: least: cmov\w*
 */
template <class T> static const T &least_of(const T &a, const T &b)
{
    if (b < a)
        return b;
    return a;
}
template <class T> static const T &greatest_of(const T &a, const T &b)
{
    if (a < b)
        return b;
    return a;
}
struct Rect {
    float left, top, right, bottom;
};
extern "C" {
void sorted(const Rect &x, Rect *o)
{
    *o = {least_of(x.left, x.right), least_of(x.top, x.bottom), greatest_of(x.left, x.right),
          greatest_of(x.top, x.bottom)};
}
long least(const long *p) { return least_of(p[0], p[1]); }
}
