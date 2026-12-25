/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 [expr.const]/5: a null or a dangling pointer in a constexpr
   function */
constexpr int null(int n)
{
    int *p = nullptr;
    return *p + n;
}
constexpr int dangling(int n)
{
    int *p = &n;
    {
        int inner = 1;
        p = &inner;
    }
    int other = 2;
    return *p + other;
}
constexpr int &local(int n)
{
    int v = n;
    return v;
}
constexpr int used(int n)
{
    int &r = local(n);
    return r;
}
constexpr int a = null(1);
constexpr int b = dangling(1);
constexpr int c = used(1);
