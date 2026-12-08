// The direct VIR builder: a class passed in memory is a copy the callee
// may change ([expr.call]/7), a large class by value, an alignment-specifier
// on a local ([dcl.align]; its address
// is checked in the VIR dump, not here: casts are not built yet), and a value-initialized class.
/* cxx-run-vflags: -fvir-cxx=only */
struct Big {
    long v[4];
};
struct Huge {
    long v[12];
};

long scribble(Big b)
{
    b.v[0] = 100;
    return b.v[0] + b.v[3];
}

long sum(Huge h)
{
    long s = 0;
    for (int i = 0; i < 12; i++)
        s += h.v[i];
    h.v[0] = -1;
    return s;
}

Huge make(long a)
{
    Huge h;
    for (int i = 0; i < 12; i++)
        h.v[i] = a + i;
    return h;
}

struct Plain {
    int a;
    long b;
};

int main()
{
    Big b = {{1, 2, 3, 4}};
    if (scribble(b) != 104 || b.v[0] != 1)
        return 1;
    Huge h = make(1);
    if (sum(h) != 78 || h.v[0] != 1)
        return 2;
    if (sum(make(0)) != 66)
        return 3;
    alignas(64) int x = 5;
    alignas(32) Big c = {{0, 0, 0, 0}};
    char pad = 0;
    alignas(16) char d[3] = {1, 2, 3};
    if (x + c.v[0] + pad + d[2] != 8)
        return 5;
    Plain p = Plain();
    if (p.a || p.b)
        return 6;
    return 0;
}
