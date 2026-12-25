/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2 [expr.const]/13, [meta.const.eval]: consteval members and
   operators, immediate invocations in default member initializers, and
   __builtin_is_constant_evaluated.  The exit status is the number of wrong
   values */
consteval int two()
{
    return 2;
}
struct Scale {
    int by;
    consteval int times(int n) const
    {
        return n * by;
    }
    static consteval int one()
    {
        return 1;
    }
};
struct Box {
    int value = two();
};
constexpr int where()
{
    if (__builtin_is_constant_evaluated())
        return 1;
    return 2;
}
constexpr Scale three{3};
constexpr int folded = where();
int main()
{
    int one = 1;
    Box box;
    int local = where();
    static int kept = where();
    return (three.times(4) != 12 * one) + (Scale::one() != one) +
           (box.value != 2 * one) + (folded != one) + (local != 2 * one) +
           (kept != one);
}
