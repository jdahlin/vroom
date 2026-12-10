/* diag-flags: -std=c++98 */
/* diag-differs: clang's message names the variable */
/* A local class's member reads an enclosing function's reference. */
void f()
{
    int c;
    int &r = c;
    struct A {
        int g() { return r; }
    };
}
