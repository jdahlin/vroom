// A discarded class prvalue that needs destruction is materialized and destroyed at the end of its
// full-expression ([class.temporary]/2, /4), and a comma's temporaries in reverse order of construction;
// T t = (a, T(x)) constructs t from the right operand ([expr.comma]/1, [class.copy.elision]/1).
extern "C" int printf(const char *, ...);
struct T {
    int v;
    T(int v = 0) : v(v) { printf("C%d\n", v); }
    T(const T &o) : v(o.v + 100) { printf("copy%d\n", v); }
    ~T() { printf("D%d\n", v); }
};
struct A {
    int x;
    ~A() { printf("DA%d\n", x); }
};
struct M {
    ~M() { printf("~M\n"); }
};
template <class... U> int fold(U... u) { return ((T(u), 1), ...); }
static T mk() { return T(9); }
/* a statement that initializes a subobject discards nothing */
struct B {
    T t;
    B() : t(20) {}
    B(int) : B() { printf("delegated\n"); }
};
struct Pair {
    T a, b;
};
int main(int argc, char **)
{
    M{};
    M();
    (T(1), T(2));
    printf("-\n");
    argc ? T(3) : T(4);
    T{5}, printf("mid\n");
    A{6};
    A();
    static_cast<void>(A{7});
    (void)T(8);
    mk();
    printf("-\n");
    fold(1, 2);
    for (T(10); argc < 2; argc++)
        printf("loop\n");
    if (T(11); argc)
        printf("if\n");
    T t = (T(70), T(71));
    printf("%d\n", t.v);
    B b(0);
    Pair p{T(30), T(31)};
    Pair q = p;
    auto copy = [p, q] { return p.a.v + q.b.v; };
    printf("%d\n", copy());
}
