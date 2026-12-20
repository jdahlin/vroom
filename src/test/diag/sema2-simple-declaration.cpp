/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.pre] simple-declarations sema2 analyses: variables, with and without
   an initializer, several declarators, and function declarations, also
   repeated before a definition */
int a;
int b = 1, c, d = 2;
int f();
int f();
int f()
{
    return 0;
}
int main();
int main()
{
    return 0;
}
