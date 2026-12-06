// [expr.ref]/6.1, [expr.sub]/2: the object expression of a static member,
// E1[E2] discarded, reads nothing: a pointer one past the end designates
// it as well as any (clang accepts (&s)[1].k and (&s)[1].f(1)).
struct S {
    static constexpr int k = 42;
    static constexpr int f(int n) { return n * k + 2; }
} s;
static_assert((&s)[1].k == 42, "");
static_assert((&s)[1].f(1) == 44, "");

int main(int argc, char **)
{
    return S::f(argc) - 44;
}
