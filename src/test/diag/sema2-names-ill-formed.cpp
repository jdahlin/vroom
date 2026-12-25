/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [basic.lookup.unqual], [dcl.constexpr]: what a name may not do */
int f()
{
    return undeclared;
}
int g()
{
    int later = 1;
    {
        return inner;
    }
}
int x = 1;
constexpr int c = x;
int h(int p)
{
    constexpr int d = p;
    return d;
}
/* [expr.const]/4: a const integral variable is usable in constant
   expressions only when initialized by a constant expression, not
   volatile, and once its initializing declaration is reached */
int runtime();
const int runtime_const = runtime();
constexpr int from_runtime = runtime_const;
volatile const int volatile_const = 2;
constexpr int from_volatile = volatile_const;
extern const int defined_later;
constexpr int before_definition = defined_later;
const int defined_later = 3;
