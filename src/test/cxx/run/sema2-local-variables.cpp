/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [stmt.dcl] functions whose blocks declare variables compile and
   run (nothing reads a variable yet) */
struct S {
};
int f(int a)
{
    int x = 1;
    S s;
    {
        int a = 2;
    }
    return 4;
}
int main()
{
    int y = 5, z;
    constexpr int c = 6;
    return 4;
}
