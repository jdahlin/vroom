/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [over.match.best]: what overload resolution cannot rank yet is refused,
   never guessed: two variadic candidates that both use the ellipsis */
int p(int, ...);
int p(int, int, ...);
int q()
{
    return p(1, 2, 3);
}
