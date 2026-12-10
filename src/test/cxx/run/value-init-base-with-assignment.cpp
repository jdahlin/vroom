/* [dcl.init]/8: T() of a class whose empty base declares an operator=
   only: value-initialized, the members zero */
extern "C" int printf(const char *, ...);

class A
{
    void operator=(const A &);
};

struct B : A {
    int x, y;
};

int main()
{
    B b = B();
    printf("%d %d\n", b.x, b.y);
    return 0;
}
