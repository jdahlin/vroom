/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: an object of a constexpr function it has no value for yet is
   refused, never taken as not constant */
constexpr int narrow(int n)
{
    __int128 wide = n;
    return n;
}
constexpr int s = narrow(3);
