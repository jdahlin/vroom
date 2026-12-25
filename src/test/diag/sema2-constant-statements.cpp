/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 [expr.const]/5: what a constexpr function's statements may not do
   in a constant expression */
int global;
constexpr int writes(int n)
{
    global = n;
    return n;
}
constexpr int spins(int n)
{
    while (true)
        ;
    return n;
}
constexpr int unset(int n)
{
    int x;
    x += n;
    return x;
}
constexpr int skipped(int n)
{
    switch (n) {
        int y;
    case 0:
        return y;
    }
    return 0;
}
constexpr int w = writes(1);
constexpr int s = spins(1);
constexpr int u = unset(1);
constexpr int k = skipped(0);
