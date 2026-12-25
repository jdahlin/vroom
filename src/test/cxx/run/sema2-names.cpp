/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [expr.prim.id.unqual] names read: a local variable from its
   slot, a global from its symbol, a constexpr variable as its value, an
   inner block's variable hiding an outer one; a function's parameters are
   stored to slots and read from them */
int g = 7;
constexpr int c = 3;
int pick(int a, int b, int unused)
{
    int x = b;
    {
        int b = a;
    }
    return x;
}
int main()
{
    int x = g;
    int y = x;
    {
        int x = c;
        int z = x;
    }
    constexpr int e = c;
    int w;
    return y;
}
