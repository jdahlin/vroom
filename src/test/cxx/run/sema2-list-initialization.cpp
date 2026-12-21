/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-requires: os!=windows */
/* (not on Windows: sema2 refuses Microsoft's bit-field layout) */
/* sema2: [dcl.init.list] of classes: an aggregate's members from the
   elements in order ([dcl.init.aggr]/4), the rest from their default
   member initializers or empty lists (/5), nested braces, a single
   element of the class itself (/3.2), T{...} ([expr.type.conv]/2); a
   class with constructors by overload resolution (/3.7), an empty list
   by its default constructor (/3.6) */
struct Point {
    int x;
    int y;
};

/* an element's `this` in a member function is the function's object, not
   the aggregate's (a default member initializer's is the aggregate's,
   [class.mem]/9) */
struct Counter {
    int n;
    int step = n + 1;
    Counter next(const Counter &by) const { return Counter{n + by.n}; }
};

struct Line {
    Point from;
    Point to;
    int weight = 7;
};

struct Flags {
    unsigned low : 3;
    unsigned high : 5;
    bool on;
};

struct Sum {
    int total;
    Sum() : total(100)
    {
    }
    Sum(int a, int b) : total(a + b)
    {
    }
};

int length(Line l)
{
    return l.to.x - l.from.x + l.to.y - l.from.y;
}

int x_of(Point p)
{
    return p.x;
}

int main()
{
    Point p{1, 2};
    Point q = {3};
    Point zero{};
    Line l{{1, 1}, {4, 5}};
    Line partial{p};
    Flags f{5, 17, true};
    Sum s{2, 3};
    Sum d = {};
    Point copy{p};
    int r = 0;
    r = r + (p.x != 1) + (p.y != 2) * 2 + (q.x != 3) * 4 + (q.y != 0) * 8;
    r = r + (zero.x != 0) * 16 + (zero.y != 0) * 16;
    r = r + (length(l) != 7) * 32 + (l.weight != 7) * 64;
    r = r + (partial.from.y != 2) * 128 + (partial.to.x != 0) * 128;
    r = r + (f.low != 5) * 256 + (f.high != 17) * 256 + (f.on != true) * 256;
    r = r + (s.total != 5) * 512 + (d.total != 100) * 512;
    r = r + (copy.y != 2) * 1024;
    r = r + (x_of(Point{9, 0}) != 9) * 2048 + (Sum{4, 4}.total != 8) * 4096;
    Counter one{1};
    Counter three = one.next(Counter{2});
    r = r + (three.n != 3) * 8192 + (three.step != 4) * 16384;
    return r != 0;
}
