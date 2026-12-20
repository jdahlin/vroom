/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [expr.prim.id.unqual]: names sema2 analyses: variables of a block, of a
   function's parameters, of a namespace; constexpr variables in constant
   expressions; a variable named in its own initializer */
int g = 1;
constexpr int c = 2;
constexpr int d = c;
namespace N {
int n = 3;
int f()
{
    return n;
}
}
int f(int a, int b)
{
    int x = a;
    int y = x;
    {
        int a = b;
    }
    return g;
}
int h(int p);
int h(int q)
{
    int self = self;
    return q;
}
int main()
{
    constexpr int e = d;
    return e;
}
