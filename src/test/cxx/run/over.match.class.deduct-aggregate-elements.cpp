/* cxx-run-flags: -std=c++20 */
/* [over.match.class.deduct]/1.5: the aggregate deduction candidate takes
   the elements' declared types: a braced initializer of a dependent element
   deduces nothing, a non-dependent subaggregate takes its elements'
   initializers by brace elision */
template <typename T> struct S
{
    T x;
    T y;
};
template <typename T> struct C
{
    S<T> s;
    T t;
};
template <typename T> struct D
{
    S<int> s;
    T t;
};
template <typename T, typename U> struct P
{
    T *p;
    U u;
};

int main()
{
    C c = {{1u, 2u}, 3};
    D d = {1, 2, 3L};
    int i = 4;
    P p = {&i, 'x'};
    static_assert(sizeof(c.t) == sizeof(int));
    static_assert(sizeof(d.t) == sizeof(long));
    static_assert(sizeof(p.u) == 1);
    if (p.u != 'x')
        return 1;
    return c.s.y + d.s.y + *p.p - 2 - 2 - 4 + c.t - 3;
}
