/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2 (doc/PLAN-sema2.md S2-2): main's return value is the exit status
   ([basic.start.main]/5) */
int main()
{
    return 42;
}
