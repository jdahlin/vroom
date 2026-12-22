/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.fct.spec]/2: a bit-field is not virtual */
struct S {
    virtual int x : 3;
};

/* [dcl.fct]/11: a member function template's return type too */
template <class T> struct A {
    template <class U> T f();
};
A<int[2]> a;

/* a range-for of bindings with a bad range: the body is analysed too */
void g()
{
    for (auto [b, c] : undeclared) {
        int *p = 1;
    }
}
