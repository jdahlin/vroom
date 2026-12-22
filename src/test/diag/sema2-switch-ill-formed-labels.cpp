/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [stmt.switch]/2: the labels beside an ill-formed one are compared, in
   clang's order: equal values, then each range [ext:gnu_case_ranges] that
   holds one, at the range */
void f(int x)
{
    switch (x) {
    case 1LL << 40:
        break;
    case 3:
        break;
    case 3:
        break;
    case 5 ... 9:
        break;
    case 7:
        break;
    }
}
void g(int x)
{
    switch (x) {
    case 7:
    case 8:
    case 5 ... 9:
    case 9 ... 12:
    case 20:
        break;
    }
}
/* [dcl.enum]/5: one past the widest type is no value the enumeration
   holds */
enum Widest { C = ~(unsigned __int128)0, D };
/* [ext:clang_diagnostics] no warning of a changed value for a constexpr
   variable of namespace scope */
constexpr const long big = 0x100000000L;
constexpr int quiet = big;
int warned = big;
struct S {
    static constexpr int member = big;
};
void h()
{
    constexpr int local = big;
}
