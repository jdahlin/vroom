// [class.base.init]/4: a class with a direct non-virtual base A and a
// virtual A inherited through B: the implicit constructors and copy
// constructor name each A subobject itself, no conversion to an ambiguous A
extern "C" int printf(const char *, ...);

struct A {
    int a;
    A() : a(1) {}
    A(const A &o) : a(o.a + 10) {}
};
struct B : virtual A {
    int b = 2;
};
struct C : A, B {
    int c = 3;
};

int main()
{
    C x;
    B &bx = x;
    A &va = bx;
    va.a = 5;
    C y(x);
    B &by = y;
    A &vy = by;
    printf("%d %d %d\n", vy.a, y.b, y.c);
    return 0;
}
