/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [abi:mangle.array-type]: a value-dependent array bound in a
   function template's signature is written as its expression (a
   template parameter T_, N + 1 as plT_Li1E), as clang (review on #1514:
   the bound was left out) */
template <int N> int bound(int (*p)[N]) { return N; }
template <int N> int after(int (*p)[N + 1]) { return N; }

int main()
{
    int three[3];
    int five[5];
    return bound(&three) * 10 + after<4>(&five) != 34;
}
