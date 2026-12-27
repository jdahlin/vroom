/* [temp.inst]/3, [basic.def.odr]/10: a static data member that is odr-used is
   instantiated and initialized, though the code that names it never runs or is
   not emitted */
int sum;
int add(int i)
{
    sum += i;
    return sum;
}
struct Ended {
    ~Ended()
    {
    }
};
template <int I> struct A {
    static int v;
};
template <int I> int A<I>::v = add(I);
template <int I> int variable = add(I);
template <int I> struct Quiet {
    static int v;
    static Ended e;
};
/* (never named: not instantiated) */
template <int I> int Quiet<I>::v = add(1000000);

int other;
inline int unused_inline()
{
    return A<10>::v;
}
static int unused_static()
{
    return A<100>::v + variable<1000>;
}
template <class T> int unused_template()
{
    return A<100000>::v;
}

int main()
{
    if (&A<1>::v == &other)
        return 1;
    if (false)
        (void)A<10000>::v;
    if (sizeof(Quiet<1>) != 1 || sizeof(Quiet<1>::v) != sizeof(int))
        return 2;
    return sum == 11111 ? 0 : 3;
}
