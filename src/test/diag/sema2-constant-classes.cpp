/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 [expr.const]/5: an inactive union member, a mutable member of an
   object of static storage duration */
union Either {
    int i;
    unsigned u;
};
struct Cache {
    mutable int n;
    int m;
};
constexpr Cache held{1, 2};
constexpr unsigned inactive()
{
    Either e{1};
    return e.u;
}
constexpr unsigned a = inactive();
constexpr int b = held.n;
