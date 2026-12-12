// [over.match.call]/1: a call whose postfix-expression is the address of
// an overload set resolves the call over that set; a class's non-static
// member functions are no candidates (their address is a pointer to
// member).
static int f(int x) { return x + 1; }
static int f(char) { return 100; }
namespace N {
int h(int x) { return x * 2; }
int h(double) { return 200; }
}
struct A {
    int m(char) { return 300; }
    static int m(int x) { return x * 3; }
    int g() { return (&A::m)('a'); }
};

int main()
{
    if ((&f)(1) != 2 || (&f)('a') != 100)
        return 1;
    if ((&N::h)(4) != 8 || (&N::h)(1.0) != 200)
        return 2;
    A a;
    if ((&A::m)(5) != 15 || a.g() != 3 * 'a')
        return 3;
    return 0;
}
