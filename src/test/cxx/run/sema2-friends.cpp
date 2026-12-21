/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [class.friend] friend functions and classes: private members
   used by a friend function defined in its class, one declared there and
   defined in its namespace, a friend operator, a friend class declared
   first by its friend declaration ([namespace.memdef]/3), hidden friends
   found by argument-dependent lookup ([basic.lookup.argdep]/4.3) */
namespace geo {
class Inspector2;
class Point {
    int x = 0, y = 0;
    friend class Inspector2;
    friend int norm1(const Point &p) { return p.x + p.y; }
    friend Point make(int a, int b);
    friend Point operator+(const Point &a, const Point &b)
    {
        Point r;
        r.x = a.x + b.x;
        r.y = a.y + b.y;
        return r;
    }

  public:
    int sum() const { return norm1(*this); }
};
class Inspector2 {
  public:
    static int x_of(const Point &p) { return p.x; }
};
Point make(int a, int b)
{
    Point p;
    p.x = a;
    p.y = b;
    return p;
}
}
class Other {
    int secret = 7;
    friend int peek(const Other &);
};
int peek(const Other &o) { return o.secret; }
/* a hidden friend first declared in one class and befriended by a
   second: argument-dependent lookup through the second finds it
   ([basic.lookup.argdep]/4.3) */
struct Y2;
struct X2 {
    friend int both(int, Y2 *) { return 32; }
};
struct Y2 {
    friend int both(int, Y2 *);
};

int main()
{
    geo::Point p = geo::make(2, 3);
    geo::Point q = geo::make(2, 3);
    Other other;
    Y2 y2;
    return (both(1, &y2) != 32) + (norm1(p) != 5) + 2 * (p.sum() != 5) + 4 * ((p + q).sum() != 10) + 16 * (geo::Inspector2::x_of(q) != 2) +
           8 * (peek(other) != 7);
}
