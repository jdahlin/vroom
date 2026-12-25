/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.inst]/2: a data member that is a reference to a class template's
// specialization does not instantiate it: its argument may be completed
// later (WebCore's RectEdges<BorderEdge>, whose default constructor's
// requires-clause asks whether BorderEdge has one)
template <class T> struct Edges {
    Edges() requires(__is_constructible(T)) : s{} {}
    explicit Edges(int) : s{{1}, {2}} {}
    T s[2];
};
class Edge;
using BorderEdges = Edges<Edge>;
struct Counted {
    Counted() {}
    Counted(const Counted &) { copies++; }
    static inline int copies = 0;
};
struct Painter {
    // (its copy, which is not trivial, copies the references)
    struct Sides {
        int a{1};
        const BorderEdges &edges;
        BorderEdges &&moved;
        bool c{true};
        Counted counted;
    };
    struct Copied {
        const BorderEdges &edges;
        Counted counted;
    };
    int paint(const Sides &) const;
};
static_assert(sizeof(Painter::Sides) == 4 * sizeof(void *));
class Edge
{
  public:
    Edge() : n(3) {}
    Edge(int i) : n(i) {}
    int n;
};
int Painter::paint(const Sides &s) const
{
    return s.edges.s[1].n + s.moved.s[1].n + s.a;
}
int main()
{
    BorderEdges e;
    Painter::Copied one{e, {}};
    Painter::Copied other = one;
    if (&other.edges != &e || Counted::copies != 1)
        return 1;
    return Painter().paint({1, e, BorderEdges(0)}) - 6;
}
