/* diag-vxx-flags: -std=c++23 -fsema2 */
/* P0847R7 (C++23 [dcl.fct]/6): where an explicit object parameter may not be */
struct A {
    static void b(this A);
    virtual void c(this A);
    void d(this A) const;
    void e(this A = {});
};
void f(this int);
struct B {
    int v;
    void a(this B b)
    {
        this->v = 1;
        v = 2;
    }
};
void g(B b)
{
    b.a(1);
}
void (*fp)(this int);
int several(int a, int *p)
{
    return auto(a, a) + p[a, a];
}
