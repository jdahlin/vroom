/* cxx-run-flags: -std=c++20 */
/* sema (doc/PLAN-sema.md S2-2): main's return value is the exit status
   ([basic.start.main]/5) */
int main()
{
    return 42;
}
