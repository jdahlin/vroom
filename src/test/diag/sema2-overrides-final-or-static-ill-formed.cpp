/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [class.virtual]/4: "If a virtual function f in some class B is marked with
   the virt-specifier final and in a class D derived from B a function D::f
   overrides B::f, the program is ill-formed."; [class.dtor]/13: an implicit
   destructor overrides too */
struct F {
    virtual ~F() final;
};
struct F2 {
    virtual ~F2() final;
};
struct Implicit : F {};
struct Declared : F {
    ~Declared();
};
struct Both : F, F2 {};
struct Under : Implicit {};
template <class T> struct Of : T {};
Of<F> of;
/* clang: a static member function that would override */
struct A {
    virtual void f();
    virtual void g(int) const;
    virtual void r() &;
};
struct S : A {
    static void f();
    static void g(int);
    static void g(long);
    static void r();
};
struct I : A {};
struct J : I {
    static void f();
};
struct T : A {
    template <int = 0> static void f();
    static void r(int);
};
template <class U> struct P : A {
    static void g(U);
};
P<int> hides;
P<long> overloads;
/* (said of an instantiation, not of a template) */
template <class U> struct Unused : A {
    static void f();
    struct Nested : A {
        static void f();
    };
};
template <class U> void unused()
{
    struct Local : A {
        static void f()
        {
        }
    };
}
template <class U> struct Constrained : A {
    static void f()
        requires(sizeof(U) == 4);
};
Constrained<int> constrained;
template <class U> struct Outer {
    struct Nested : A {
        static void f();
    };
};
Outer<int>::Nested nested;
template <class U> void used()
{
    struct Local : A {
        static void f()
        {
        }
    } local;
}
template void used<int>();
template <class U> struct Explicit {};
template <> struct Explicit<int> : A {
    static void f();
};
