/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 [expr.const]: what a constant expression may not do to an object
   of static storage duration */
struct Point {
    int x;
    int y;
    constexpr void clear()
    {
        x = 0;
    }
};
constexpr Point origin{1, 2};
Point variable{1, 2};
constexpr int reads()
{
    return variable.x;
}
constexpr int clears(int n)
{
    origin.x;
    return n;
}
constexpr int a = variable.y;
constexpr int b = reads();
