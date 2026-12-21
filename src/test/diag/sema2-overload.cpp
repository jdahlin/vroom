/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [over.match.best]: calls overload resolution decides; no diagnostic.
   One viable candidate of two (f(int) cannot take two arguments); an
   exact match beats the ellipsis (h); a variadic function with and
   without arguments past its parameters (m); a function declared twice
   is one candidate (k); of two that both use the ellipsis, the one that
   matches more arguments by its parameters (p) */
int f(int);
int f(int, ...);
int c()
{
    return f(1, 2);
}
int h(int, int);
int h(int, ...);
int d()
{
    return h(1, 2);
}
int k(int);
int k(int);
int e()
{
    return k(1);
}
int m(int, ...);
int n()
{
    return m(1);
}
int o()
{
    return m(1, 2, 3);
}
int p(int, ...);
int p(int, int, ...);
int q()
{
    return p(1, 2, 3);
}
