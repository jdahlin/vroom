/* cxx-run-flags: -std=c++20 */
/* [class.cdtor]/4 in constant evaluation: a virtual call during a
   constructor or destructor calls the final overrider in that
   constructor's class, and a base already constructed keeps its own type
   while the derived class initializes its other bases.  [class.dtor]/9: an
   implicit destructor that calls only constexpr destructors is constexpr,
   so a constexpr destructor of a class with such a subobject is valid. */
#include <stdio.h>

struct Pad { int padding = 7; };

struct A {
    virtual constexpr char f() const { return 'A'; }
    char a = f();
    constexpr ~A() {}
};
struct Plain : A {};  // implicit destructor, constexpr
struct B : Pad, Plain {
    constexpr char f() const override { return 'B'; }
    char b = f();
    constexpr ~B() {}
};
struct C : Pad, A {
    constexpr char f() const override { return 'C'; }
    A *other;
    char c = f();
    char seen = other->f();
    constexpr C(A *o) : other(o) {}
    constexpr ~C() {}
};
struct D : Pad, B, C {
    constexpr char f() const override { return 'D'; }
    char d = f();
    constexpr D() : C(static_cast<B *>(this)) {}
    constexpr ~D() {}
};

constexpr bool check()
{
    D d;
    return d.B::a == 'A' && d.b == 'B' && d.c == 'C' &&
           /* while C is constructed, D's B is a complete B (at run time the
              call is undefined, [class.cdtor]/4: not printed) */
           d.seen == 'B' && d.d == 'D' && d.f() == 'D';
}
static_assert(check());

int main()
{
    constexpr bool checked = check();
    printf("%d\n", checked);
    return 0;
}
