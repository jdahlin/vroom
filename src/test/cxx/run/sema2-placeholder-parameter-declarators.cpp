/* [dcl.fct]/18: which declarators declare an abbreviated function template:
   the parser records it where it reads the parameters (SyntaxFact) */
template <class T> concept Any = true;

static auto trailing(Any auto x) -> decltype(x)
{
    return x;
}
/* a placeholder that is no parameter's: no template */
static auto deduced(int x)
{
    return x + 1;
}
static decltype(auto) forwarded(int x)
{
    return (deduced(x));
}
/* nor one of a lambda in a default argument */
static int defaulted(int x = [](auto y) { return y; }(3))
{
    return x;
}
struct S {
    int v;
    int first(auto x) const;
    int second(auto x, auto y) const
    {
        return v + x + y;
    }
    static int count(auto... all)
    {
        return sizeof...(all);
    }
    template <class T> int both(T a, auto b)
    {
        return a - b;
    }
};
int S::first(auto x) const
{
    return v - x;
}
struct Pair {
    int a, b;
};
static int bindings()
{
    Pair pairs[] = {{1, 2}, {3, 4}};
    auto [a, b] = pairs[0];
    auto &[c, d] = pairs[1];
    c = 5;
    int sum = 0;
    for (auto [x, y] : pairs)
        sum += x * y;
    int plain[1] = {a + b + d};
    return sum + plain[0];
}

int main()
{
    int (*typed)(int) = &deduced;
    S s{10};
    if (trailing(4) != 4)
        return 1;
    if (typed(1) != 2 || forwarded(2) != 3 || defaulted() != 3)
        return 2;
    if (s.first(3L) != 7 || s.second(1, 2L) != 13)
        return 3;
    if (S::count(1, 'a', 2.0) != 3 || s.both(5, 3L) != 2)
        return 4;
    if (bindings() != 1 * 2 + 5 * 4 + 1 + 2 + 4)
        return 5;
    return 0;
}
