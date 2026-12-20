/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [basic.lookup.unqual], [dcl.constexpr]: what a name may not do */
int f()
{
    return undeclared;
}
int g()
{
    int later = 1;
    {
        return inner;
    }
}
int x = 1;
constexpr int c = x;
int h(int p)
{
    constexpr int d = p;
    return d;
}
