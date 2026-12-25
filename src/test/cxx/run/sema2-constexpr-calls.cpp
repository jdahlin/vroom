/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2 [expr.const], [dcl.constexpr]: constexpr functions evaluated in
   constant expressions and called at run time.  The exit status is the
   number of wrong values */
constexpr int id(int n)
{
    int copy = n;
    return copy;
}
constexpr int size = id(3);
int a[size];
int result = id(size);
constexpr int add(int x, int y)
{
    return x + y;
}
constexpr int twice(int n)
{
    int n2 = add(n, n);
    {
        int inner = add(n2, id(0));
        return inner;
    }
    return 0;
}
constexpr int fib(int n)
{
    return n < 2 ? n : fib(n - 1) + fib(n - 2);
}
constexpr void nothing(int n)
{
    id(n);
    return;
}
constexpr int discards(int n)
{
    nothing(n);
    ;
    const int c = n + 1;
    return c;
}
constexpr int big = fib(20);
int b[twice(2) + discards(1)];
int statically = add(fib(10), 1);
int chained = discards(big);
int main()
{
    int run = id(7);
    constexpr int local = add(size, 4);
    static int kept = twice(5);
    return (result != 3) + (sizeof(a) != 3 * sizeof(int)) +
           (sizeof(b) != 6 * sizeof(int)) + (statically != 56) +
           (chained != 6766) + (run != 7) + (local != 7) + (kept != 10) +
           (fib(run) != 13) + (twice(run) != 14);
}
