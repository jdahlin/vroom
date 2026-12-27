/* diag-vxx-flags: -std=c++20  -fconstexpr-steps=1200000 -fconstexpr-depth=6 */
/* sema2: [implimits]: -fconstexpr-steps=N lets a constant evaluation take
   more than clang's 1048576 steps (Boost.Multiprecision's tests), and
   -fconstexpr-depth=N says how deep its calls nest */
constexpr int alternate(int n)
{
    int sum = 0;
    for (int i = 0; i < n; i++)
        sum += i & 1;
    return sum;
}
constexpr int nested(int n)
{
    if (n == 0)
        return 0;
    return 1 + nested(n - 1);
}
static_assert(alternate(550000) == 275000);
static_assert(alternate(650000) == 325000);
static_assert(nested(5) == 5);
static_assert(nested(6) == 6);
