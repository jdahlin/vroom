/* cxx-run-vflags: -fvir-cxx=only */
/* [dcl.fct.default]: a default argument outside any aggregate, which the
   direct VIR builder took for a default member initializer; and an
   aggregate's default member initializer using `this` */
struct Pair {
    int a, b;
};
static int sum(Pair p = Pair{1, 2}, int c = 3)
{
    return p.a * 100 + p.b * 10 + c;
}
struct Agg {
    int a;
    int b = a + 1;
};
int main()
{
    Agg g{4};
    return sum() != 123 || g.b != 5;
}
