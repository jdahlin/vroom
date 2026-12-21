/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: a constexpr function's statements it does not execute yet are
   refused, never taken as not constant */
constexpr int sign(int n)
{
    if (n < 0)
        return -1;
    return 1;
}
constexpr int s = sign(3);
