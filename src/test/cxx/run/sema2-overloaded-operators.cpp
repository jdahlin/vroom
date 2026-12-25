/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [over.match.oper] operators of class operands as calls of
   operator functions: members ([over.binary]/1: x.operator@(y)) and
   non-members found by unqualified and argument-dependent lookup
   (operator@(x, y)), unary ([over.unary]), compound and simple
   assignment ([over.ass]: the class's own operator= beside its implicit
   copy assignment), overload resolution among them */
namespace geometry {
struct Vec {
    int x;
    int y;
    Vec operator+(const Vec &o) const { return Vec{x + o.x, y + o.y}; }
    Vec operator-() const { return Vec{-x, -y}; }
    Vec &operator+=(int k)
    {
        x = x + k;
        y = y + k;
        return *this;
    }
    Vec &operator=(int k)
    {
        x = k;
        y = k;
        return *this;
    }
    int operator*() const { return x * 100 + y; }
};
/* found by argument-dependent lookup from main */
Vec operator*(Vec v, int k) { return Vec{v.x * k, v.y * k}; }
Vec operator*(int k, Vec v) { return Vec{v.x * k + 1, v.y * k + 1}; }
int operator%(const Vec &a, long b) { return a.x + 1000; }
int operator%(const Vec &a, int b) { return a.x + 2000; }
} // namespace geometry

struct Flags {
    unsigned bits;
};
Flags operator|(Flags a, Flags b) { return Flags{a.bits | b.bits}; }
Flags operator~(Flags a) { return Flags{~a.bits}; }
Flags &operator&=(Flags &a, Flags b)
{
    a.bits = a.bits & b.bits;
    return a;
}

/* a derived operand binds the base's parameter ([over.best.ics]/6) */
struct Tagged : Flags {
    int tag;
};

/* a temporary operand of a member operator ([class.temporary]/2) */
geometry::Vec make(int x) { return geometry::Vec{x, x}; }

int main()
{
    geometry::Vec a{1, 2};
    geometry::Vec b{3, 4};
    geometry::Vec c = a + b;
    geometry::Vec d = c * 2 + a;
    geometry::Vec e = 3 * a;
    geometry::Vec f = -d;
    f += 20;
    geometry::Vec g{0, 0};
    g = 7;
    geometry::Vec h = g;
    h = a;
    int r = 0;
    r = r + (c.x != 4) + (c.y != 6) * 2;
    r = r + (d.x != 9) * 4 + (d.y != 14) * 8;
    r = r + (e.x != 4) * 16 + (e.y != 7) * 32;
    r = r + (f.x != 11) * 64 + (f.y != 6) * 128;
    r = r + (g.x != 7) * 256 + (h.y != 2) * 512;
    r = r + (*c != 406) * 1024;
    r = r + (a % 5 != 2001) * 2048 + (a % 5L != 1001) * 4096;
    r = r + ((make(5) + a).x != 6) * 8192;
    Flags m = Flags{1} | Flags{4};
    m &= ~Flags{1};
    r = r + (m.bits != 4) * 16384;
    Tagged t;
    t.bits = 8;
    t.tag = 0;
    Flags n = t | m;
    r = r + (n.bits != 12) * 32768;
    return r != 0;
}
