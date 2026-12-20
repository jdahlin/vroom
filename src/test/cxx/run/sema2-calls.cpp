/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-units: sema2-calls-other.cpp */
/* sema2: [expr.call] calls of int functions: arguments evaluated and
   passed, results returned, overloads by their number of parameters, a
   function defined after its first call, a void call as a statement and
   as a void function's operand of return (no operators yet: pick
   chooses among its arguments); a function of the other unit */
int other(int a, int b);
int twice(int a);
void bump()
{
}
int add(int a, int b);
int add(int a)
{
    return add(a, 1);
}
int pick(int a, int b, int c)
{
    return b;
}
void again()
{
    return bump();
}
int main()
{
    bump();
    again();
    int x = add(2);
    return pick(1, twice(other(x, pick(x, 9, 4))), 3);
}
int add(int a, int b)
{
    return pick(0, a, b);
}
int twice(int a)
{
    return add(a);
}
