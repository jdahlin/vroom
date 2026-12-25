/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [basic.scope.block], [basic.def.odr], [basic.def]: what a
   declaration-statement may not declare */
struct S;
int f(int a)
{
    int a = 1;              /* [basic.scope.block]/2 */
    return 0;
}
int g()
{
    int b;
    int b;                  /* [basic.def.odr]/1 */
    return 0;
}
int h()
{
    S s;                    /* [basic.def]/5 */
    return 0;
}
int k(int c)
{
    typedef long c;         /* [basic.scope.block]/2 */
    return 0;
}
int m()
{
    constexpr int d;        /* [dcl.constexpr]/10 */
    return 0;
}
