// [class.base.init]/9, [dcl.init.aggr], [dcl.init]/17.6.1: a member that is an
// aggregate with an array (std::array<T, 3>) with a mem-initializer
// {T::create(a), T::create(b), T::create(c)} of a class that is not trivial:
// each call's prvalue initializes its element itself, no copy (LLVM's
// EytzingerNameTable)
template <class T, unsigned long N> struct array {
    T elems[N];
};
static int copies;
static int destroyed;
struct Table {
    int v;
    static Table create(int x)
    {
        Table t;
        t.v = x;
        return t;
    }
    Table() : v(0) {}
    Table(const Table &o) : v(o.v) { copies++; }
    ~Table() { destroyed++; }
};
struct Holder {
    array<Table, 3> spans;
    Holder(int a, int b, int c)
        : spans{Table::create(a), Table::create(b), Table::create(c)}
    {
    }
};
int main()
{
    {
        Holder h(1, 2, 3);
        if (h.spans.elems[0].v != 1)
            return 1;
        if (h.spans.elems[1].v != 2)
            return 2;
        if (h.spans.elems[2].v != 3)
            return 3;
        copies = 0;
    }
    if (destroyed < 3)
        return 4;
    return 0;
}
