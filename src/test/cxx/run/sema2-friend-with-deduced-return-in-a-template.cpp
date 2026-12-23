/* cxx-run-flags: -std=c++20 -fsema2 */
/* [dcl.spec.auto]/12: a friend defined in a class template is a templated entity: its return type is deduced at instantiation, from returns of dependent and other types */
template <class I> struct A {
    I i;
    friend auto larger(const A &a, const A &b)
    {
        if (a.i == b.i)
            return a.i;
        if constexpr (sizeof(I) == sizeof(int))
            return 7;
        else
            return 9LL;
    }
    friend auto nothing(A &a)
    {
        a.i++;
    }
};
int main()
{
    A<int> a{1}, b{2};
    A<long long> c{3}, d{4};
    static_assert(sizeof(larger(a, b)) == sizeof(int));
    static_assert(sizeof(larger(c, d)) == sizeof(long long));
    nothing(a);
    return !(larger(a, b) == 2 - 0 + 0 && larger(c, d) == 9);
}
