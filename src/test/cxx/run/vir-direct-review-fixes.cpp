// The direct VIR builder: a class passed in memory is a copy the callee
// may change ([expr.call]/7), a large class by value, an alignment-specifier
// on a local ([dcl.align], and a value-initialized class.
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

volatile int mmio = 3;
int order[2], steps = 0;
Big slots[2];
int slot()
{
    order[steps++] = 2;
    return 1;
}
Big source()
{
    order[steps++] = 1;
    return Big{{8, 0, 0, 0}};
}
int pick(int v)
{
    switch (v) {
    case 5 ... 3:
        return 1;
    default:
        return 0;
    }
}
/* a call, so that the address's low bits are read at run time */
bool aligned(const void *p, long n)
{
    return (reinterpret_cast<long>(p) & (n - 1)) == 0;
}

/* [expr.reinterpret.cast]/5: from integers narrower than a pointer */
void *from_int(int x) { return reinterpret_cast<void *>(x); }
void *from_unsigned(unsigned x) { return reinterpret_cast<void *>(x); }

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
    if (!aligned(&x, 64) || !aligned(&c, 32) || !aligned(d, 16))
        return 4;
    (steps, mmio);
    slots[slot()] = source();
    if (order[0] != 1 || order[1] != 2 || slots[1].v[0] != 8)
        return 7;
    if (pick(0) || pick(4))
        return 8;
    if (reinterpret_cast<long>(from_int(-1)) != -1 ||
        reinterpret_cast<long>(from_unsigned(~0u)) != 0xffffffffL)
        return 9;
    Plain p = Plain();
    if (p.a || p.b)
        return 6;
    return 0;
}
