/* cxx-run-flags: -std=c++20 -fsema2 */
/* [expr.cast]/4, [expr.reinterpret.cast]/11: a cast notation to a
   reference to an incomplete class is the reinterpret_cast, also of a
   member of an unrelated class */
struct Point {
    int x;
};
struct Quad;
struct Pair {
    const Quad &first() const
    {
        return (const Quad &)points[0];
    }
    const Quad &second() const
    {
        return (const Quad &)points[1];
    }
    Point points[2];
};
struct Quad {
    Point corner;
};

int main()
{
    Pair p{{{3}, {4}}};
    return p.first().corner.x + p.second().corner.x - 7;
}
