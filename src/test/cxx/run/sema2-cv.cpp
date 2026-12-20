/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-units: sema2-cv-other.cpp sema2-cv-another.cpp */
/* sema2: [dcl.type.cv] cv-qualified variables and returns.  A const
   variable of namespace scope has internal linkage ([basic.link]/3.2):
   the other two units each define their own `limit`, which would not
   link if it were external; one declared extern keeps external linkage
   and is read from another unit; a volatile const one is external; a
   const local and a const return read as int ([conv.lval]/1,
   [expr.type]/2).  (This unit defines no internal const of its own:
   clang -O0 emits none it can fold, and sema2 emits every variable it
   defines.)  Exit status 40: the last unit's `limit`. */
extern const int shared;
const volatile int flag = 4;
const int seven()
{
    return 7;
}
int pick(int a, int b)
{
    return b;
}
int other_limit();
int another_limit();
int main()
{
    const int local = seven();
    /* (no if or operators yet: each value is read, one is the status) */
    return pick(pick(local, shared),
                pick(pick(flag, other_limit()), another_limit()));
}
