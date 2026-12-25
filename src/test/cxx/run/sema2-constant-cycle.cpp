/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: lowering a read of a variable whose initializer reads itself
   ends (it recursed until the stack ran out); never called, the value
   being indeterminate */
int cycle()
{
    const int a = a;
    return a;
}
int main()
{
    return 0;
}
