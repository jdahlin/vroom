/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2 [expr.const]: aggregates, their members and member functions in a
   constant expression.  The exit status is the number of wrong values */
struct Point {
    int x;
    int y = 7;
    constexpr int sum() const
    {
        return x + y;
    }
    constexpr void move(int by)
    {
        x += by;
        this->y += by;
    }
};
struct Segment {
    Point from;
    Point to;
};
constexpr int local(int n)
{
    Point p{n, n + 1};
    p.move(2);
    p.x *= 3;
    Point *q = &p;
    q->y++;
    Segment s{{1, 2}, {n}};
    s.to.move(1);
    int &first = s.from.x;
    first += 10;
    return p.sum() * 10000 + s.from.sum() * 100 + s.to.sum();
}
constexpr Point origin{3, 4};
constexpr int member = origin.x * 10 + origin.y;
constexpr int called = origin.sum();
constexpr int value = local(5);
static_assert(member == 34 && called == 7);
int main()
{
    int one = 1;
    return (local(5 * one) != value) + (member != 34 * one) +
           (called != 7 * one);
}
