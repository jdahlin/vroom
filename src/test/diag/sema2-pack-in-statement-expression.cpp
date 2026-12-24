/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [temp.variadic]/7: a statement of a statement expression does not make the
   pack named before it one that was not named */
void g();
int f(int, int);
template <class... T> void unexpanded(T... xs)
{
    f(xs, ({ g(); 0; }));
}
template <class... T> int expanded(T... xs)
{
    return (f(xs, ({ g(); 0; })) + ... + 0);
}
template int expanded(int, int);
