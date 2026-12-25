/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.stc]: storage classes sema2 analyses: static and extern functions
   and variables, their redeclarations, static locals, mutable members */
static int f();
int f()
{
    static int calls = 0;
    static int unset;
    return calls;
}
extern int g();
extern int x;
extern int x;
int x = 1;
static int y;
extern int y;
struct S {
    mutable int m;
};
