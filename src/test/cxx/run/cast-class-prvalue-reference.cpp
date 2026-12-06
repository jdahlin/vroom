// [expr.static.cast]/4: a class prvalue cast to a reference to const or an
// rvalue reference binds to the temporary it materializes; the cast to an
// lvalue reference of the xvalue that gives is a reinterpret_cast
// ([expr.cast]/4.4).  The temporary is const when the cast's type is
// ([expr.const]/4: usable in constant expressions, CWG2126).
struct A {
    int n;
};
A &b = (A &)(const A &)A{1};
A &&c = (A &&)(const A &)A{2};
const A &e = (A &)(A &&)A{3};
static_assert(b.n == 1, "");
static_assert(c.n == 2, "");

int main() {
    if (b.n != 1 || c.n != 2 || e.n != 3)
        return 1;
    const A &l = static_cast<const A &>(A{4});
    A &&r = static_cast<A &&>(A{5});
    return l.n + r.n != 9;
}
