/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2 [expr.const]/13: immediate invocations, replaced by their values.
   The exit status is the number of wrong values */
consteval int square(int n)
{
    return n * n;
}
consteval int sum(int n)
{
    int total = 0;
    for (int i = 0; i <= n; i++)
        total += square(i);
    return total;
}
consteval bool odd(int n)
{
    return n % 2 != 0;
}
constexpr int offset = sum(3);
int main()
{
    int one = 1;
    int size = sizeof(square(one));
    return (square(7) != 49 * one) + (sum(4) != 30 * one) +
           (offset != 14 * one) + (odd(3) != (one == 1)) +
           (size != 4 * one);
}
