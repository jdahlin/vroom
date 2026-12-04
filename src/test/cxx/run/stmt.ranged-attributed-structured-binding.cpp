// [stmt.ranged]/1: the for-range-declaration's attribute-specifier-seq
// before a structured binding ([dcl.struct.bind]), by value, const & and
// && (llvm's XCOFFLinkGraphBuilder: for ([[maybe_unused]] auto [K, V] : ...))
struct P {
    int a, b;
};
int main()
{
    P ps[3] = {{1, 2}, {3, 4}, {5, 6}};
    int s = 0;
    for ([[maybe_unused]] auto [k, v] : ps)
        s += k * v;
    for ([[maybe_unused]] const auto &[k, v] : ps)
        s += k;
    for ([[maybe_unused]] auto &&[k, v] : ps) {
        v += 1;
        s += v;
    }
    if (s != 44 + 9 + 15 || ps[2].b != 7)
        return 1;
    return 0;
}
