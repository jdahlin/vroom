/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.constexpr], [basic.start.main]: what constexpr and consteval may
   not do */
constexpr int a;              /* /10: not initialized */
consteval int b = 1;          /* /1: consteval variable */
int c();
constexpr int c();            /* /1: redeclared constexpr */
constexpr int d();
consteval int d();            /* /1: redeclared consteval */
struct S {
    constexpr int m;          /* /1: non-static data member */
};
constexpr int main()          /* [basic.start.main]/3 */
{
    return 0;
}
