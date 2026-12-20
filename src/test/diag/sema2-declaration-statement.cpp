/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [stmt.dcl]: declaration-statements sema2 analyses: variables of a
   block, blocks within blocks, names that hide outer ones */
struct S {
};
int x = 1;
int f(int a, int b)
{
    int x = 2;              /* hides ::x */
    int y, z = 3;
    S s;
    constexpr int c = 4;
    typedef int I;
    I i = 5;
    {
        int a = 6;          /* an inner block may hide a parameter */
        int y = 7;
    }
    return 0;
}
struct T {
    int m(int p)
    {
        int q = 8;
        return 9;
    }
};
int main()
{
    int r;
    return 0;
}
