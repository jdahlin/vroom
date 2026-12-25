/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-units: sema2-storage-other.cpp */
/* sema2: [dcl.stc] storage classes: static functions and variables are
   local to the object (clang -O0's symbols), an extern variable is read
   from the other unit, an extern declaration defined later is the same
   variable, static locals of one name in one function and in two get
   their discriminators and keep their values (no operators yet: pick
   chooses among its arguments) */
extern int shared;
extern int later;
static int hidden = 5;
static int pick(int a, int b)
{
    return b;
}
static int pick(int a, int b);
int pick_hidden()
{
    return pick(0, hidden);
}
int locals()
{
    static int s = 6;
    {
        static int s = 7;
        return s;
    }
}
int other_locals()
{
    static int s = 8;
    static int unset;
    return pick(unset, s);
}
int main()
{
    return pick(pick(later, shared), pick(locals(), pick(other_locals(), pick_hidden())));
}
int later = 3;
