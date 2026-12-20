/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.fct]: parameters sema2 analyses: named and unnamed, (void), the
   ellipsis, overloads by parameter-type-list, redeclarations */
int f(int a, long b);
int f(int, long);           /* the same function */
int f(int x, long y)
{
    return 1;
}
int f(char);                /* an overload */
int f(void);
int f(...);
int f(double, ...);
struct S;
void g(S);                  /* incomplete: fine in a declaration */
struct S {
    int m(int);
    int m(char);
    int n(S s)
    {
        return 2;
    }
};
void g(S s)
{
}
namespace N {
struct T {
};
int h(T, T, S);
}
int main()
{
    return 0;
}
