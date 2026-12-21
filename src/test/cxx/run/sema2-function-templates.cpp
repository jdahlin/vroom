/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [temp.deduct.call] function templates called with deduced
   arguments: T by value, by reference and through a pointer to const,
   recursion into the same specialization, specializations of int, long
   and double, a template in a namespace, a dependent call found by
   argument-dependent lookup at instantiation ([temp.dep.candidate]).
   The symbols are clang's ([abi:mangle.template-args]); the exit status
   is the number of wrong values */
template <class T> T twice(T a)
{
    return a + a;
}
template <class T> T maxof(T a, T b)
{
    if (a < b)
        return b;
    return a;
}
template <class T> T total(T n)
{
    T s = 0;
    for (T i = 1; i <= n; i++)
        s += i;
    return s;
}
template <class T> T fact(T n)
{
    if (n <= 1)
        return 1;
    return n * fact(n - 1);
}
template <class T> void bump(T &r)
{
    r = r + 1;
}
namespace ns
{
struct Pair {
    int a, b;
};
int sum(Pair p)
{
    return p.a + p.b;
}
template <class T> T id(T a)
{
    return a;
}
template <class T> const T *pick(const T *a, const T *b, bool first)
{
    if (first)
        return a;
    return b;
}
} // namespace ns
/* sum is not visible from added: found by ADL on ns::Pair */
template <class T> int added(T value)
{
    return sum(value);
}
int main()
{
    int wrong = 0;
    int k = 41;
    bump(k);
    wrong += twice(21) != 42;
    wrong += twice(5L) != 10;
    wrong += maxof(3, 9) != 9;
    wrong += maxof(2.5, 1.5) != 2.5;
    wrong += total(10) != 55;
    wrong += fact(5) != 120;
    wrong += k != 42;
    int a = 1, b = 2;
    wrong += ns::id(3) != 3;
    wrong += *ns::pick(&a, &b, false) != 2;
    ns::Pair p;
    p.a = 3;
    p.b = 4;
    wrong += added(p) != 7;
    return wrong;
}
