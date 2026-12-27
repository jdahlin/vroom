// [over.match.oper]/2 with [expr.ass]/1: an overloaded assignment written
// as an operator evaluates its right operand before the left, of a member
// and of a non-member operator function.
int order[8], steps = 0;
struct C {
    int v = 0;
    C &operator=(int x)
    {
        v = x;
        return *this;
    }
};
struct Pair {
    long a, b;
};
C &operator+=(C &c, Pair p)
{
    c.v += static_cast<int>(p.a + p.b);
    return c;
}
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
Pair pair()
{
    order[steps++] = 1;
    Pair p = {1, 2};
    return p;
}

int main()
{
    left() = right();
    left() += pair();
    if (order[0] != 1 || order[1] != 2 || order[2] != 1 || order[3] != 2)
        return 1;
    return c.v - 8;
}
