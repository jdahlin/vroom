/* vtest-expect exit=0
   [class.copy.elision]/1.1: a constexpr variable that is the function's
   result object has its value there, and is not destroyed */
int copies, destroyed;
struct Large {
    long a, b, c;
    int d;
    constexpr Large(int x) : a(x), b(2), c(3), d(4) {}
    constexpr Large(const Large &o) : a(o.a), b(o.b), c(o.c), d(o.d)
    {
        if (!__builtin_is_constant_evaluated())
            copies++;
    }
    constexpr ~Large()
    {
        if (!__builtin_is_constant_evaluated())
            destroyed++;
    }
    constexpr bool is(int x) const { return a == x && b == 2 && c == 3 && d == 4; }
};
struct Small {
    int a;
    constexpr Small(int x) : a(x) {}
    constexpr Small(const Small &o) : a(o.a) {}
};
Large large()
{
    constexpr Large made = 7;
    return made;
}
Large read_first(int *value)
{
    constexpr Large made(8);
    *value = static_cast<int>((&made)->a);
    return made;
}
Large one_of_two(bool first)
{
    constexpr Large made(9);
    if (first)
        return made;
    return Large(10);
}
Large each(bool first)
{
    if (first) {
        constexpr Large made(11);
        return made;
    }
    const Large other(12);
    return other;
}
Small small()
{
    constexpr Small made = 13;
    return made;
}
template <class T> T generic()
{
    constexpr T made(14);
    return made;
}
int main()
{
    {
        const Large a = large();
        if (!a.is(7) || copies || destroyed)
            return 1;
        int value = 0;
        Large b = read_first(&value);
        if (!b.is(8) || value != 8 || copies || destroyed)
            return 2;
        Large c = each(true), d = each(false);
        if (!c.is(11) || !d.is(12) || copies || destroyed)
            return 3;
        if (small().a != 13)
            return 4;
        Large e = generic<Large>();
        if (!e.is(14) || copies || destroyed)
            return 5;
        if (generic<Small>().a != 14)
            return 6;
        auto in_lambda = [] {
            constexpr Large made(15);
            return made;
        };
        Large f = in_lambda();
        if (!f.is(15) || copies || destroyed)
            return 7;
    }
    if (destroyed != 6)
        return 8;
    Large g = one_of_two(true);
    if (!g.is(9) || copies != 1)
        return 9;
    if (!one_of_two(false).is(10))
        return 10;
    return 0;
}
