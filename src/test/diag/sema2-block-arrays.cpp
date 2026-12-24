/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [dcl.array]/8: the bound a block's extern declaration does not see */
extern int x[];
int x[10];
void f()
{
    static_assert(sizeof(x) == 40);
    extern int x[];
    int a = sizeof(x);
    {
        extern int x[10];
        static_assert(sizeof(x) == 40);
    }
    int c = sizeof(x);
}
