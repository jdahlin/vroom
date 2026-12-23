/* cxx-run-flags: -std=c++23 -fsema2 */
/* cxx-run-requires: os!=windows */
/* P2448R2, P2242R3: a constexpr function need not be able to produce a constant expression in C++23 (test/diag/sema2-constexpr-before-cxx23.cpp: C++20) */
struct N {
    N() : v(3)
    {
    }
    ~N()
    {
    }
    int v;
};
constexpr int variable(int i)
{
    if (i == 0)
        return 4;
    N n;
    return n.v;
}
static_assert(variable(0) == 4);
constexpr int parameter(N n)
{
    return n.v;
}
constexpr N returned()
{
    return N();
}
struct Destroyed {
    N n;
    constexpr ~Destroyed()
    {
    }
};
struct Compared {
    int v;
    bool operator==(Compared o) const
    {
        return v == o.v;
    }
};
struct Compares {
    Compared c;
    constexpr bool operator==(const Compares &) const = default;
};
int main()
{
    Destroyed d;
    return !(variable(1) == 3 && parameter(d.n) == 3 && returned().v == 3 &&
             Compares{{2}} == Compares{{2}} && Compares{{1}} != Compares{{2}});
}
