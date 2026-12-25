/* cxx-run-flags: -std=c++20 -fsema2 */
// [basic.scope.pdecl]: a class or typedef-name that a class declares after a
// member function is not what the function's return type and parameters name
// (a namespace's Style, Unit), but its body names it ([class.mem]/6)
namespace web
{
namespace Style
{
struct Edge {
    int v;
};
} // namespace Style
typedef short Unit;
namespace layout
{
class Box
{
  public:
    Box(Style::Edge e, Unit u) : m{{e.v}, u} {}
    Style::Edge edge() const { return m.edge; }
    Unit unit(Style::Edge) const { return static_cast<Unit>(sizeof(Unit)); }
    int style() const
    {
        Style s = m;
        return s.edge.v;
    }

  private:
    struct Style {
        web::Style::Edge edge;
        int unit;
    };
    typedef long long Unit;
    Style m;
};
} // namespace layout
} // namespace web
int main()
{
    web::layout::Box b(web::Style::Edge{3}, 1);
    static_assert(sizeof(b.unit(b.edge())) == 2, "");
    if (b.unit(b.edge()) != 8)
        return 1;
    return b.edge().v - b.style();
}
