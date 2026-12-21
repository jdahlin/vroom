/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2 [expr.const]: constructors, destructors, class values, unions and
   mutable members in a constant expression.  The exit status is the number
   of wrong values */
struct Base {
    int b;
    constexpr Base(int v) : b(v)
    {
    }
    constexpr int bee() const
    {
        return b;
    }
};
struct Derived : Base {
    int d;
    int e = 3;
    constexpr Derived(int v) : Base(v + 1), d(v)
    {
        e += v;
    }
};
struct Pair {
    int x;
    int y;
};
struct Count {
    int *p;
    constexpr Count(int *p) : p(p)
    {
    }
    constexpr ~Count()
    {
        *p += 1;
    }
};
union Either {
    int i;
    unsigned u;
};
struct Cache {
    mutable int n;
    int m;
};
constexpr Pair make(int a)
{
    return Pair{a, a + 1};
}
constexpr int take(Pair p)
{
    p.x += 100;
    return p.x + p.y;
}
constexpr int classes(int n)
{
    Derived x(n);
    Base &r = x;
    int total = r.bee() + x.d * 10 + x.e * 100;
    Pair p = make(n);
    Pair q = p;
    q.x = 9;
    p = q;
    total += take(p) * 1000 + p.x;
    total += make(2).y;
    int counted = 0;
    for (int i = 0; i < 3; i++) {
        Count c(&counted);
    }
    Either e{1};
    e.u = 5;
    Cache cache{1, 2};
    cache.n = 7;
    return total + counted * 100000 + static_cast<int>(e.u) * 1000000 +
           cache.n + cache.m;
}
constexpr Derived fixed(4);
constexpr Cache held{1, 2};
constexpr int value = classes(2);
static_assert(fixed.b == 5 && fixed.d == 4 && fixed.e == 7 && held.m == 2);
int main()
{
    int one = 1;
    return classes(2 * one) != value;
}
