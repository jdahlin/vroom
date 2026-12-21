/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [expr.log.and], [expr.log.or], [expr.cond], [expr.comma]: the
   right operand of && and || evaluated only when the left does not
   decide, one operand of ?: evaluated, a comma's left operand first */
int calls;
bool yes()
{
    calls = calls * 10 + 1;
    return true;
}
bool no()
{
    calls = calls * 10 + 2;
    return false;
}
int counted(int v)
{
    calls = calls * 10 + 3;
    return v;
}
constexpr int folded = (1 && 2) + (0 || 0) + (3 ? 4 : 5);
static_assert(folded == 5);
static_assert(!(0 && 1 / 0));

int main()
{
    if (yes() && no())
        return 1;
    if (calls != 12)
        return 2;
    calls = 0;
    if (no() && yes())
        return 3;
    if (calls != 2)
        return 4;
    calls = 0;
    bool b = yes() || no();
    if (!b || calls != 1)
        return 5;
    calls = 0;
    int *p = &calls;
    int *q = 0;
    if (!(p && !q))
        return 6;
    int x = 3;
    int y = 4;
    /* /7.2: the usual arithmetic conversions: long */
    long z = x > y ? x : 10L;
    if (z != 10)
        return 7;
    /* /5: lvalues of the same type: an lvalue */
    (x < y ? x : y) = 9;
    if (x != 9 || y != 4)
        return 8;
    calls = 0;
    int c = no() ? counted(1) : counted(2);
    if (c != 2 || calls != 23)
        return 9;
    calls = 0;
    int d = (counted(5), counted(6));
    if (d != 6 || calls != 33)
        return 10;
    (x, y) = 1;
    if (y != 1)
        return 11;
    calls = 0;
    x > 0 ? (void)yes() : (void)no();
    if (calls != 1)
        return 12;
    if (folded != 5)
        return 13;
    return 0;
}
