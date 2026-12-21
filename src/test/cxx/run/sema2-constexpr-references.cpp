/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2 [expr.const]: references and pointers to the objects of a constexpr
   function's calls, each value computed at compile time and again at run
   time.  The exit status is the number of wrong values */
constexpr void swap(int &a, int &b)
{
    int t = a;
    a = b;
    b = t;
}
constexpr void bump(int *p)
{
    if (p != nullptr)
        ++*p;
}
constexpr int &larger(int &a, int &b)
{
    return a > b ? a : b;
}
constexpr int twice(const int &v)
{
    return v * 2;
}
constexpr int run(int n)
{
    int x = n, y = n + 3;
    swap(x, y);
    bump(&x);
    bump(nullptr);
    larger(x, y) += 100;
    int &r = larger(x, y);
    int *p = &r;
    *p += 1;
    int **pp = &p;
    **pp += 1;
    const int &t = x;
    int z = twice(t) + twice(y) + 14;
    bool same = &r == p && &x != &y;
    return z * 100 + *p + same;
}
static_assert(run(1) == 23108);
constexpr int value = run(5);
int main()
{
    int one = 1;
    return (run(one) != 23108) + (run(5 * one) != value);
}
