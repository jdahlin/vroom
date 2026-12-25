/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 [expr.const]/13: an immediate invocation that is no constant
   expression */
consteval int square(int n)
{
    return n * n;
}
int f(int n)
{
    return square(n);
}
