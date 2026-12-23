/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.variadic]/5: a pack named only by the template arguments of a
   member's template-id is one the expansion expands */
template <int... I> struct Sequence {};

struct Sum {
    int total = 0;
    template <int N> void add()
    {
        total = total * 10 + N;
    }
    template <int N> void operator()()
    {
        add<N>();
    }
};

template <int... I, class F> void by_dot(Sequence<I...>, F &f)
{
    (f.template operator()<I>(), ...);
}
template <int... I, class F> void by_name(Sequence<I...>, F &f)
{
    (f.template add<I>(), ...);
}
template <int... I, class F> void by_arrow(Sequence<I...>, F *f)
{
    (f->template add<I>(), ...);
}
template <int... I, class F> void by_qualified(Sequence<I...>, F &f)
{
    (f.F::template add<I>(), ...);
}

int main()
{
    Sum dot, name, arrow, qualified;
    by_dot(Sequence<1, 2>(), dot);
    by_name(Sequence<3, 4>(), name);
    by_arrow(Sequence<5, 6>(), &arrow);
    by_qualified(Sequence<7, 8>(), qualified);
    return dot.total != 12 || name.total != 34 || arrow.total != 56 ||
           qualified.total != 78;
}
