// [basic.start.static], [class.mem], [dcl.init.ref]: constant data that holds addresses: a pointer converted to an integer, a pointer to a member of a lifetime-extended temporary, a union with a data member pointer initialized through another member; and a static in a statement expression of an initializer
struct S { int a, b; };
const int &r = S{1, 2}.b;
const int *p = &r;

int g;
unsigned long address = (unsigned long)&g;

struct C { int m; };
union U { int i; int C::*member; };
U u = {42};
U zero = {};

int f()
{
    int n = ({ static int x = 7; x; });
    return n;
}

int pass(int v) { return v; }
int h() { return pass(({ static int y = 9; y; })); }

int main()
{
    if (*p != 2 || p != &r)
        return 1;
    if (address != (unsigned long)&g)
        return 2;
    if (u.i != 42)
        return 3;
    if (zero.member != nullptr)
        return 4;
    if (f() != 7)
        return 5;
    if (h() != 9)
        return 6;
    return 0;
}
