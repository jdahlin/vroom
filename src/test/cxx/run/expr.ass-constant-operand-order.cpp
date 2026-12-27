// [expr.ass]/1: "The right operand is sequenced before the left operand": in
// constant evaluation too, of a built-in assignment, a compound one and an
// operator function's, member or not; a call written with its name keeps
// [expr.call]'s order.
struct Log {
    int order = 0;
    constexpr int note(int digit)
    {
        order = order * 10 + digit;
        return digit;
    }
};
struct Member {
    int v = 0;
    constexpr Member &operator=(int x)
    {
        v = x;
        return *this;
    }
};
struct Apart {
    int v = 0;
};
constexpr Apart &operator+=(Apart &a, int x)
{
    a.v += x;
    return a;
}
template <class T> constexpr T &left(Log &log, T &t)
{
    log.note(1);
    return t;
}
constexpr int built_in()
{
    Log log;
    int x = 0;
    left(log, x) = log.note(2);
    return log.order;
}
constexpr int compound()
{
    Log log;
    int x = 0;
    left(log, x) += log.note(2);
    return log.order;
}
constexpr int member()
{
    Log log;
    Member m;
    left(log, m) = log.note(2);
    return log.order;
}
constexpr int apart()
{
    Log log;
    Apart a;
    left(log, a) += log.note(2);
    return log.order;
}
static_assert(built_in() == 21);
static_assert(compound() == 21);
static_assert(member() == 21);
static_assert(apart() == 21);
int main()
{
    if (built_in() != 21 || compound() != 21)
        return 1;
    if (member() != 21 || apart() != 21)
        return 2;
    return 0;
}
