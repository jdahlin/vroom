/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 [expr.const]/5: calls that are no constant expression */
int mutable_global = 1;
constexpr int undefined(int);
constexpr int reads(int n)
{
    return n + mutable_global;
}
constexpr int falls(int n)
{
}
constexpr int endless(int n)
{
    return endless(n + 1);
}
constexpr int divides(int n)
{
    return 1 / n;
}
constexpr int self(int n)
{
    int x = x;
    return x;
}
constexpr int u = undefined(1);
constexpr int r = reads(1);
constexpr int f = falls(1);
constexpr int e = endless(0);
constexpr int d = divides(0);
constexpr int s = self(0);
static_assert(divides(1) == 1);
static_assert(divides(1) == 2);
