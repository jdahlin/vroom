// [class.copy.elision]/1.1 a returned variable in an inner block of a class
// with a destructor: destroyed when the block is left without the return
/* cxx-run-vflags: -fvir-cxx=only */
static int live, destroyed;

struct Guard {
    long v;
    explicit Guard(long x) : v(x) { live++; }
    Guard(const Guard &o) : v(o.v) { live++; }
    ~Guard() { live--; destroyed++; }
};

__attribute__((noinline)) Guard pick(long x)
{
    for (;;) {
        Guard g(x++);
        if (g.v >= 12)
            return g;
    }
}

__attribute__((always_inline)) inline Guard inlined(long x)
{
    for (;;) {
        Guard g(x);
        if (x > 5)
            return g;
        x += 4;
    }
}

int main()
{
    {
        Guard a = pick(10);
        if (a.v != 12 || live != 1)
            return 1;
    }
    if (live != 0)
        return 2;
    if (destroyed != 3)
        return 3;
    {
        Guard c = inlined(7);
        Guard d = inlined(1);
        if (c.v != 7 || d.v != 9 || live != 2)
            return 4;
    }
    return live != 0 || destroyed != 3 + 2 + 2;
}
