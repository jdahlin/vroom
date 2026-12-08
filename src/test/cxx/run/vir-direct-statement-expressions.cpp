/* cxx-run-vflags: -fvir-cxx=only */
/* [ext:gnu_statement_expressions] in the direct VIR builder: the value is
   computed while the block's locals live, which are destroyed in reverse
   order; a class result, a void one, one left by break, and one on a path
   not taken */
static int order;
struct Log {
    int id;
    ~Log() { order = order * 10 + id; }
};
struct Pair {
    int a, b;
};
static int scalar()
{
    return ({
        Log one{1};
        Log two{2};
        one.id * 10 + two.id;
    });
}
static int object()
{
    Pair p = ({
        Pair q{3, 4};
        q;
    });
    return p.a * 10 + p.b;
}
static int left(int n)
{
    int sum = 0;
    for (int i = 0; i < 5; i++)
        sum += ({
            Log l{3};
            if (i == n)
                break;
            i;
        });
    return sum;
}
static int skipped(bool take)
{
    int v = take ? ({
        Log l{4};
        l.id;
    })
                 : 0;
    ({ v += 1; });
    return v;
}
int main()
{
    if (scalar() != 12 || order != 21)
        return 1;
    if (object() != 34)
        return 2;
    order = 0;
    if (left(2) != 1 || order != 333)
        return 3;
    order = 0;
    if (skipped(false) != 1 || order != 0)
        return 4;
    if (skipped(true) != 5 || order != 4)
        return 5;
    return 0;
}
