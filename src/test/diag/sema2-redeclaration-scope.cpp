/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [basic.scope.declarative]/4, [over.load]: a declaration redeclares or
   overloads only the declarations of its name in its own scope; one of
   an enclosing scope it hides ([basic.scope.hiding]), whatever its kind
   or return type.  No diagnostic. */
int f(int);
int v;
namespace n
{
void f(int);
int v(int);
namespace m
{
char f(int);
}
} // namespace n
struct S {
    void f(int);
    int v(int);
};
