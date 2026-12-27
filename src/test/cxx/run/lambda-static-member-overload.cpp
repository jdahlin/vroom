/* cxx-run-flags: -std=c++20 */
// [expr.prim.lambda.closure]/12, [over.call.func]/3: a member's name in a
// lambda without an object calls a static overload; [expr.prim.lambda.capture]/7
// a generic lambda does not capture this for a static member template.
struct A {
    int f(char *) { return 1; }
    static int f(int) { return 2; }
    static int g()
    {
        return [] { return f(3); }();
    }

    template <class P> static int up(P &, int j) { return j; }
    int m = 0;
    int h(int j)
    {
        auto l = [&](auto *p) { return up(*p, j); };
        static_assert(sizeof(l) == sizeof(void *));
        return l(this);
    }
};

int main() { return A::g() != 2 || A().h(5) != 5; }
