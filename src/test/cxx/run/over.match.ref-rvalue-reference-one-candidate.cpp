// [over.match.ref]/1.2: for an rvalue reference the candidates are the
// conversion functions yielding a prvalue or xvalue of a reference-compatible
// type; the others (here a reference result and an unrelated type) are not.
struct I {
    int v;
};
struct B {
    I *p;
    operator I *() const { return p; }
    operator I &() const { return *p; }
    operator long() const { return 3; }
};
static int f(I *&&p) { return p->v; }
static int h(long &&n) { return (int)n; }
int main()
{
    I i{7};
    B b{&i};
    if (f(b) != 7)
        return 1;
    if (h(b) != 3)
        return 2;
    return 0;
}
