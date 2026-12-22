/* cxx-run-flags: -std=c++20 -fsema2 -fno-rtti */
/* sema2: [class.member.lookup]/6: a declaration in a virtual base that
   another base class derives from is hidden there, in every order of the
   bases, also one of two that are ambiguous between themselves */
/* /7, Example 1 */
struct A {
    int x;
};
struct B {
    float x;
};
struct C : public A, public B {
};
struct D : public virtual C {
};
struct E : public virtual C {
    char x;
};
struct F : public D, public E {
};
struct S {
    int v;
};
struct W {
    using U = int;
};
struct Hides : virtual W {
    using U = S;
};
struct Shows : virtual W {
};
struct Other {
    using U = S;
};
/* the type found in Other and in Hides, the one of W hidden by Hides */
struct O1 : Hides, Shows, Other {
    U u;
};
struct O2 : Hides, Other, Shows {
    U u;
};
struct O3 : Other, Hides, Shows {
    U u;
};
struct O4 : Other, Shows, Hides {
    U u;
};
struct O5 : Shows, Other, Hides {
    U u;
};
/* two sets that differ, both hidden */
struct V1 {
    static int f()
    {
        return 1;
    }
};
struct V2 {
    static int f()
    {
        return 2;
    }
};
struct Both : virtual V1, virtual V2 {
    static int f()
    {
        return 3;
    }
};
struct G : virtual V1, virtual V2, Both {
};
int main()
{
    F f;
    f.x = 'a';
    int bad = 0;
    if (sizeof(f.x) != 1 || f.E::x != 'a')
        bad = 1;
    O1 a;
    O2 b;
    O3 c;
    O4 d;
    O5 e;
    a.u.v = 1;
    b.u.v = 2;
    c.u.v = 3;
    d.u.v = 4;
    e.u.v = 5;
    if (a.u.v + b.u.v + c.u.v + d.u.v + e.u.v != 15)
        bad = 2;
    if (G::f() != 3)
        bad = 3;
    return bad;
}
