/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [over.match.best]/3: two viable functions with the same conversion
   sequences, neither better: the call is ill-formed, in either order of
   declaration (clang: "call to 'f' is ambiguous") */
int f(int);
int f(int, ...);
int a()
{
    return f(1);
}
int g(int, ...);
int g(int);
int b()
{
    return g(1);
}
