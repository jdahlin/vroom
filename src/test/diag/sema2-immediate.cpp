/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 [expr.const]/13, [expr.prim.id]: a consteval function's address
   outside an immediate function context */
consteval int one()
{
    return 1;
}
int (*p)() = one;
void f()
{
    auto q = &one;
}
