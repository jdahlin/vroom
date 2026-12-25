/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [class.temporary]/4: a temporary in a comma's discarded left
   operand lives to the end of the full-expression, after the right
   operand ([expr.comma]/1), and is destroyed once */
int x;
int destroyed;
struct T {
    ~T()
    {
        x = 7;
        destroyed++;
    }
};
int value()
{
    return (T(), x);
}
int assigned()
{
    int y = 0;
    (T(), y = x);
    return y;
}
int main()
{
    if (value() != 0 || destroyed != 1)
        return 1;
    x = 0;
    if (assigned() != 0 || destroyed != 2)
        return 2;
    x = 0;
    T(), x = 3;
    if (x != 7 || destroyed != 3)
        return 3;
    return 0;
}
