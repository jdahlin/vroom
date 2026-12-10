/* cxx-run-flags: -std=c++98 */
/* [basic.scope.pdecl]/7.2: a class first named in a member's parameter list
   is declared in the namespace around the class. */
struct C {
    int f(struct D *p);
};
D *z;
struct D {
    int v;
};
int C::f(D *p) { return p->v; }
int main()
{
    D d = {3};
    C c;
    return c.f(&d) - 3;
}
