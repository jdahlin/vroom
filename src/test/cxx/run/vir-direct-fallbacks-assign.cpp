// Once refused by the direct builder: an
// overloaded assignment written as an operator, virtual too, whose right
// operand is evaluated first ([over.match.oper]/2), and a by-value argument
// aligned above what a VIR signature records.
int order[4], steps = 0;
struct C {
    int v = 0;
    virtual void operator=(int x) noexcept { v = x; }
};
C c;
C &left()
{
    order[steps++] = 2;
    return c;
}
int right()
{
    order[steps++] = 1;
    return 5;
}
void assign() { left() = right(); }

#ifdef _WIN32
constexpr int alignment = 2048; // (link.exe of CI refuses a section of 4096)
#else
constexpr int alignment = 65536;
#endif
struct alignas(alignment) Wide {
    int v;
};
int take(Wide w) { return w.v; }

int main()
{
    assign();
    if (order[0] != 1 || order[1] != 2 || c.v != 5)
        return 1;
    static Wide w = {7};
    if (take(w) != 7)
        return 2;
    return 0;
}
