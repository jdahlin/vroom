// A base's operator=(D &) brought in by a using-declaration beats D's
// implicit copy assignment for a non-const lvalue ([over.ics.rank]/3.2.6).
struct D;
struct B {
    int calls;
    int operator=(D &);
};
struct D : B {
    using B::operator=;
    int value;
};
int B::operator=(D &) { return ++calls; }
int main()
{
    D a, b;
    a.calls = 0;
    a.value = 1;
    b.value = 2;
    if ((a = b) != 1 || a.value != 1)
        return 1;
    const D &cb = b;
    a = cb;
    if (a.value != 2)
        return 2;
    return 0;
}
