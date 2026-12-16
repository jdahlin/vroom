// [class.virtual]: a user-provided virtual operator== dispatches on the
// object, also through the rewritten != and reversed candidates
extern "C" int printf(const char *, ...);

struct Base {
    int v = 1;
    virtual ~Base() {}
    virtual bool operator==(const Base &o) const { return v == o.v; }
    bool operator!=(const Base &o) const { return !(*this == o); }
};

struct Derived : Base {
    int w = 0;
    bool operator==(const Base &o) const override { return v + w == o.v; }
};

struct Pure {
    virtual bool operator==(const Pure &) const = 0;
    virtual int key() const = 0;
};

struct Keyed : Pure {
    int k;
    explicit Keyed(int k) : k(k) {}
    bool operator==(const Pure &o) const override { return k == o.key(); }
    int key() const override { return k; }
};

static bool same(const Base &a, const Base &b) { return a == b; }
static bool differ(const Base &a, const Base &b) { return a != b; }
static bool same_pure(const Pure &a, const Pure &b) { return a == b; }

int main()
{
    Base one;
    Derived d;
    d.w = 2;
    Base three;
    three.v = 3;
    Keyed x(4), y(4), z(5);
    int r[] = {same(one, one),   same(d, one),   same(d, three),
               differ(d, one),   differ(d, three), same_pure(x, y),
               same_pure(x, z)};
    for (int i : r)
        printf("%d", i);
    printf("\n");
    return !(r[0] && !r[1] && r[2] && r[3] && !r[4] && r[5] && !r[6]);
}
