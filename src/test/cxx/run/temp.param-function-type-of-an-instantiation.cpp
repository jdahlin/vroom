/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.param]/10: a parameter whose type is a function or an array in the instantiation alone is a pointer
struct Pr { int v; };
struct T { int v = 3; };
template <class C> struct Types {
    using F = Pr(C *, int &&);
    using A = C[2];
};
template <class C> struct Ret {
    template <typename Types<C>::F op, int s = 1> static int call() { C c; return op(&c, 2).v + s; }
    template <typename Types<C>::F op> struct In { typename Types<C>::F *p = op; };
    template <typename Types<C>::A a> static int second() { return a[1].v; }
};
static inline Pr body(T *t, int &&i) { return {t->v + i}; }
T ts[2] = {{1}, {5}};
int main()
{
    Ret<T>::In<body> in;
    Ret<T>::In<&body> same;
    in = same;
    T t;
    return Ret<T>::call<body>() + in.p(&t, 1).v + Ret<T>::second<ts>() - 15;
}
