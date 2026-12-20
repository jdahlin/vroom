/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [ext:clang_vla] clang's warning and its notes, and its errors
   where a variable length array may not be */
int n = 3;
int file_scope[n];
int automatic(int m)
{
    int a[m];
    int c[m][2];
    return 0;
}
int static_array(int m)
{
    static int s[m];
    return 0;
}
int initialized(int m)
{
    int b[m] = {};
    return 0;
}
int global_bound()
{
    int g[n];
    return 0;
}
