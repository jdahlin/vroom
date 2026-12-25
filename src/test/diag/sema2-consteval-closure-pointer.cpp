/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [expr.prim.id]/4: the conversion of an immediate lambda to a pointer to
   function names an immediate function.  The lines are clang's. */
auto l1 = []() consteval { return 1; };
int (*p1)() = l1;
int (*p2)() = []() consteval { return 2; };
consteval int called(int (*p)()) { return p(); }
static_assert(called([]() consteval { return 3; }) == 3);
int fine = called([]() consteval { return 4; });
consteval int inside()
{
    int (*p)() = []() consteval { return 5; };
    return p();
}
static_assert(inside() == 5);
void f() { int (*p)() = [] { return 6; }; }
