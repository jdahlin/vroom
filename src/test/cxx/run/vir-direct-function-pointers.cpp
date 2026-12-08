// [expr.call]/1: calls through function pointers in the direct VIR builder:
// locals, a table, a member, a parameter, class results, and the pointer
// evaluated before the arguments ([expr.call]/8).
/* cxx-run-vflags: -fvir-cxx=only */
struct Pair {
    long a, b;
};
struct Big {
    long v[4];
};

int add(int x, int y) { return x + y; }
int sub(int x, int y) { return x - y; }
Pair pair(long a) { return Pair{a, a * 2}; }
Big big(long a) { return Big{{a, a + 1, a + 2, a + 3}}; }
double half(double d) { return d / 2; }

int (*const table[2])(int, int) = {add, sub};
struct Ops {
    int (*op)(int, int);
};

int apply(int (*f)(int, int), int x, int y) { return f(x, y); }

static int order;
int (*pick())(int, int)
{
    order = order * 10 + 1;
    return add;
}
int arg(int v)
{
    order = order * 10 + 2;
    return v;
}

int main()
{
    int (*f)(int, int) = sub;
    if (f(7, 2) != 5)
        return 1;
    if (table[0](3, 4) != 7 || table[1](3, 4) != -1)
        return 2;
    Ops ops{add};
    if (ops.op(10, 5) != 15)
        return 3;
    if (apply(sub, 9, 3) != 6)
        return 4;
    Pair (*p)(long) = pair;
    Pair r = p(21);
    if (r.a != 21 || r.b != 42)
        return 5;
    Big (*g)(long) = big;
    if (g(5).v[3] != 8)
        return 6;
    double (*h)(double) = half;
    if (h(3.0) != 1.5)
        return 7;
    if (pick()(arg(1), 2) != 3 || order != 12)
        return 8;
    return 0;
}
