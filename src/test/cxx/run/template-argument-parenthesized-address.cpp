// [expr.prim.paren]/1: A<(&x)> is A<&x>: one specialization, the
// address of x.
struct X {
    int v;
} x = {5};
template <X *P> struct A {
    static int get() { return P->v; }
};

int main()
{
    if (A<(&x)>::get() != 5)
        return 1;
    x.v = 9;
    return A<&x>::get() != 9;
}
