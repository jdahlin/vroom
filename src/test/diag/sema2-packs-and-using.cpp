/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [namespace.udecl]/14: two bases' functions of one signature are both
   introduced, a call of them ambiguous; [temp.variadic]/7: a pack in a
   non-type template-parameter's type; [expr.static.cast]/4: a cast to an
   array type; [impl.clang]: a template's definition is instantiated without
   its ill-formed expression statements */
struct A {
    void f(int);
    template <class T> void g(T);
};
struct B {
    void f(int);
    template <class T> void g(T);
};
struct C : A, B {
    using A::f;
    using A::g;
    using B::f;
    using B::g;
};
void calls(C c)
{
    c.f(1);
    c.g(1);
}

template <class... Ts> struct D {
    template <Ts v> struct E {};
};
template <class... Ts> void unexpanded()
{
    []<Ts a = 4>() {}();
}

int(&&two)[2] = static_cast<int[]>(42);
struct S {
} s;
auto characters = (char[])s;
auto function = (int())s;

struct Flexible {
    int count;
    int values[];
};
Flexible flexible(1, {2, 3});

template <class T> void recovers()
{
    undeclared;
    T::missing();
}
template void recovers<S>();
