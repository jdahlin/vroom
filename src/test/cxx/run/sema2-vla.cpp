/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-units: sema2-vla-other.cpp */
/* sema2: [ext:clang_vla] variable length arrays of locals: each bound
   evaluated where the array is declared, its bytes taken from the stack
   and given back where its block ends (a return gives them back too);
   arrays of constant bound in frame slots; arrays passed as pointers.
   The exit status is 0 when each call brings back its count */
int given(char *p, int n);
int given_int(int *p, int n);
int one(int n)
{
    int a[n];
    return given_int(a, n);
}
int blocks(int n)
{
    char b[n];
    int first = given(b, n);
    {
        char c[n + 1];
        int second = given(c, n + 1);
        {
            char d[4];
            return first + second + given(d, 4);
        }
    }
}
int after_block(int n)
{
    {
        char e[n * 2];
        given(e, n * 2);
    }
    char f[n];
    return given(f, n);
}
/* [expr.ass]: the array's first element written, and read back */
int written(int n)
{
    int a[n];
    *a = n * 7;
    *a += 1;
    return *a;
}
int main()
{
    return one(3) - 3 + blocks(5) - 15 + after_block(2) - 2 + written(3) -
           22;
}
