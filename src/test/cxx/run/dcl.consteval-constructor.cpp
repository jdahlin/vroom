/* [expr.const]/13, [dcl.constexpr]/2: an immediate constructor (consteval,
   with a ctor-initializer): each invocation outside an immediate function
   context is a constant expression whose value replaces the construction:
   variables, temporaries, arguments, statics, mem-initializers, default
   member initializers, templates, new-initializers */
struct A {
    int v;
    consteval A(int x) : v(x * 2) {}
};
struct D {
    int v;
    consteval D() : v(9) {}
    consteval D(int a, int b = 2) : v(a * b) {}
};
struct B {
    A a{3};
    A b;
    A c;
    B() : b(4), c{5} {}
};
struct C : A {
    C() : A(6) {}
};
template <class T> struct F {
    const char *s;
    template <class U> consteval F(const U &u) : s(u) {}
};
int first(F<int> f) { return f.s[0]; }
int get(A a) { return a.v; }
A global(7);
D global_d;
consteval int immediate(int n)
{
    A a(n);
    return a.v;
}
int main()
{
    A a(1);
    A copy = 2;
    A list{3};
    static A kept(8);
    D d;
    D e{7};
    B b;
    C c;
    A *p = new A(10);
    A array[] = {A(11), 12};
    int r = a.v + copy.v + list.v + kept.v + get(13) + get(A(14)) + global.v;
    r += b.a.v + b.b.v + b.c.v + c.v + p->v + array[0].v + array[1].v;
    r += d.v + e.v + global_d.v + immediate(15) + first("a");
    delete p;
    int twice = 1 + 2 + 3 + 8 + 13 + 14 + 7 + 3 + 4 + 5 + 6 + 10 + 11 + 12 + 15;
    if (r != 2 * twice + 9 + 14 + 9 + 'a')
        return 1;
    return 0;
}
