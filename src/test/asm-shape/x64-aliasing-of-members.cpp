/* [basic.lval]/11: a store of a double writes no pointer and no int, so what an element's
 * address is made of is read once in front of the loop.  tramp3d read ten fields
 * of its views for every number it stored.
 *
 * TARGET: x86_64-linux-gnu
 * NO-MATCH: _Z4fillRK4ViewiRd: p2align(.|\n)*movq	\(%rdi\)
 */
struct Layout {
    int stride;
    int offset;
    double *data;
};
struct View {
    const Layout &layout;
    double &operator()(int i) const
    {
        return layout.data[i * layout.stride + layout.offset];
    }
};
void fill(const View &view, int count, double &sum)
{
    for (int i = 0; i < count; i++) {
        view(i) = i;
        sum += i;
    }
}
