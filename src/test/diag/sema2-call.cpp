/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [expr.call], [stmt.expr]: calls sema2 analyses: of a function declared
   or defined before, overloads chosen by an exact match, an ellipsis, a
   call as a statement, a void call returned from a void function, a null
   statement */
int f(int a, int b);
int f(int a);
void g();
int h(int, ...);
void v()
{
    return g();
}
int caller(int x)
{
    g();
    ;
    f(x);
    int y = f(x, 2);
    return f(h(x, y, 3));
}
