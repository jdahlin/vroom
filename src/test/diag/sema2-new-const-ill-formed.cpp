/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [dcl.init]/7: "If a program calls for the default-initialization of an
   object of a const-qualified type T, T shall be a const-default-
   constructible class type or array thereof." */
struct A {
    int x;
};
struct B {
    B();
    int x;
};
struct C {
    int x = 1;
};
struct D {
    A a;
    C c;
};
struct Empty {};
typedef const A Row[4];
void f(int n)
{
    new const A;
    new const B;
    new const C;
    new const D;
    new const Empty;
    new const A();
    new const A{};
    new const A[2];
    new const C[2];
    new const A[n][3];
    new Row;
    new const int;
    new const int[2];
    new const int(1);
}
template <class T> concept New = requires { new const T; };
static_assert(!New<A> && New<B> && New<C> && !New<D> && New<Empty>);
template <class T> void make()
{
    new const T;
}
template void make<C>();
template void make<A>();
