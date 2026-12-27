// [dcl.init.general]/16: a function's result is built where the caller wants it; inlined, it
// still reads its arguments before the object they alias is assigned
extern "C" int printf(const char *, ...);

struct Three {
    Three(long a, long b, long c) : a(a), b(b), c(c) {}
    long a, b, c;
};

namespace
{
Three rotated(const Three &x)
{
    return Three(x.b, x.c, x.a);
}

Three chosen(bool first, const Three &x, const Three &y)
{
    if (first)
        return Three(x.a, y.b, x.c);
    return Three(y.a, x.b, y.c);
}

struct Counted {
    explicit Counted(int n) : n(n), self(this) { live++; }
    Counted(const Counted &o) : n(o.n + 100), self(this) { live++; }
    ~Counted() { live--; }
    int n;
    const Counted *self;
    static int live;
};
int Counted::live;

Counted made(int n)
{
    return Counted(n * 2);
}

Counted passed_on(int n)
{
    return made(n + 1);
}

struct Holder {
    Three t;
    Counted c;
    Holder(const Three &x, int n) : t(rotated(x)), c(passed_on(n)) {}
};
} // namespace

int main(int argc, char **)
{
    Three x(argc, 2, 3);
    x = rotated(x);
    printf("%ld %ld %ld\n", x.a, x.b, x.c);
    for (int i = 0; i < 4; i++)
        x = chosen(i & 1, rotated(x), x);
    printf("%ld %ld %ld\n", x.a, x.b, x.c);
    {
        Counted c = passed_on(argc + 3);
        printf("%d %d %d\n", c.n, c.self == &c, Counted::live);
        Holder h(x, 7);
        printf("%ld %ld %ld %d %d %d\n", h.t.a, h.t.b, h.t.c, h.c.n, h.c.self == &h.c,
               Counted::live);
    }
    printf("%d\n", Counted::live);
}
