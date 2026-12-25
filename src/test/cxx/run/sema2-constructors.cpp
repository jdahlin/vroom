/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [class.ctor], [class.base.init]: constructors declared in and out
   of their class, overloaded; ctor-initializers for members and bases, in
   declaration order whatever the order written ([class.base.init]/13);
   members not named default-initialized (a default member initializer, a
   class's default constructor); objects of class type initialized by
   ( expression-list ) and by default; a constructor called for a base and
   for a member; a class without a constructor of its own whose member has
   one ([class.default.ctor]/4) */
int trace = 0;
void note(int digit) { trace = trace * 10 + digit; }
struct Counter {
    int n;
    Counter() : n(7) { note(1); }
    Counter(int start) : n(start) { note(2); }
    int next() { n = n + 1; return n; }
};
struct Point {
    int x, y;
    Point(int x, int y);
    Point(int both);
};
Point::Point(int x, int y) : x(x), y(y) { note(3); }
Point::Point(int both) : y(both), x(both + 1) { note(4); }
struct Box : Point {
    Counter count;
    int width = 5;
    int height;
    Box(int w) : Point(1, 2), height(w * 2) { note(5); }
    Box() : Point(9), count(100), width(6), height(0) { note(6); }
};
struct Holder {
    Counter c;
    int extra = 3;
};
int area(Box b) { return b.width * b.height; }
int main()
{
    Counter a;
    Counter b(40);
    int r = (a.n - 7) + (b.next() - 41) * 2;
    Box box(3);
    r = r + (box.x - 1) * 4 + (box.y - 2) * 8 + (box.count.n - 7) * 16 +
        (box.width - 5) * 32 + (box.height - 6) * 64;
    Box other;
    r = r + (other.x - 10) * 128 + (other.y - 9) * 256 +
        (other.count.n - 100) * 512 + (other.width - 6) * 1024;
    Holder h;
    r = r + (h.c.n - 7) * 2048 + (h.extra - 3) * 4096;
    r = r + (area(box) - 30) * 8192;
    /* the constructors ran in this order: a, b, box (Point, Counter, Box),
       other (Point, Counter, Box), h's Counter */
    r = r + (trace != 123154261) * 16384;
    return r != 0; /* (an exit status keeps eight bits) */
}
