/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [expr.const]/13, [expr.prim.id]/4: a pointer to an immediate member function
   is formed in an immediate function context only, and is no result of a
   constant expression.  The lines are clang's. */
struct A {
    int v = 3;
    consteval int get() const { return v; }
    static consteval int one() { return 1; }
};
consteval int through(int (A::*p)() const) { return (A().*p)(); }
consteval int called(int (*p)()) { return p(); }

static_assert(through(&A::get) == 3);
static_assert(called(&A::one) == 1);
int fine = through(&A::get) + called(A::one);

auto bad = &A::get;
constexpr auto kept = &A::get;
void f()
{
    int (A::*local)() const = &A::get;
    int (*other)() = &A::one;
}
