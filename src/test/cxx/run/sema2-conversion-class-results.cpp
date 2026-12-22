/* cxx-run-flags: -std=c++20 -fsema2 -fno-rtti */
/* cxx-run-requires: os!=windows */
/* [class.conv.fct]: a conversion function that yields an object of a class
   that is not trivial: made once ([dcl.init]/17.6.1), destroyed with the
   variable or at the end of the full-expression; the left operand of ->*
   converted to a pointer ([over.built]) */
int alive = 0;
struct Counted {
    int v;
    Counted(int v) : v(v) { alive++; }
    Counted(const Counted &other) : v(other.v + 100) { alive++; }
    ~Counted() { alive--; }
    operator int() const { return v * 10 + alive; }
};
struct ToCounted {
    int v;
    operator Counted() const { return Counted(v); }
};
int by_reference(const Counted &c)
{
    return c.v;
}
int returned(ToCounted t)
{
    Counted c = t;
    return c;
}
struct X {
    int pad;
    int m;
};
struct ToX {
    X *p;
    operator X *() const { return p; }
};
int main()
{
    int seen = by_reference(ToCounted{7});
    if (seen != 7 || alive != 0)
        return 1;
    int out = returned(ToCounted{8});
    if (out != 81 || alive != 0)
        return 2;
    X x{1, 8};
    ToX to{&x};
    int X::*mp = &X::m;
    if (to->*mp != 8)
        return 3;
    return 0;
}
