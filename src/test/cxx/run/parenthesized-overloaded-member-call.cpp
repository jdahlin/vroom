// [expr.prim.paren]/1: a parenthesized overloaded member function call
// (p->f)(args...) resolves as a member function call.

struct S {
    int f(int a) { return a + 1; }
    int f(int a, int b) { return a + b; }
};

int main() {
    S s;
    S *p = &s;
    if ((p->f)(3, 4) != 7)
        return 1;
    if ((s.f)(5) != 6)
        return 2;
    return 0;
}
