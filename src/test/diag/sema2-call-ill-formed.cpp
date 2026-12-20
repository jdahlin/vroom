/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [over.match.viable], [basic.lookup.unqual], [stmt.return],
   [dcl.constexpr]: calls that are ill-formed */
int f(int a, int b);
void g();
int h()
{
    return f(1);
}
int i()
{
    return undeclared(1);
}
int j()
{
    return g();
}
constexpr int k = f(1, 2);
