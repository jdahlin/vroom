/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [stmt.return]/2 void functions, returning with no operand or
   flowing off their end */
void f()
{
    return;
}
void g()
{
}
int main()
{
    return 3;
}
