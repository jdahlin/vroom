// dominating-conditions: a compare that the branches in front of it decide is a
// constant: x == y then x != y, x < y then y < x, a compare or its complement,
// and var <= 0 || (unsigned long)(unsigned)(var - 1) < UINT_MAX (an interval).
// ROW: dominating-conditions
// STAGE: simplify-dominating
// FLAGS: -fvir-cxx=only
// CHECK-NOT: _Z4eqneii: call
// CHECK-NOT: _Z4ltgtii: call
// CHECK-NOT: _Z5orcmpii: call
// CHECK-NOT: _Z5rangei: call
extern void unreachable_branch();
void eqne(int x, int y)
{
    if (x == y && x != y)
        unreachable_branch();
}
void ltgt(int x, int y)
{
    if (x < y && y < x)
        unreachable_branch();
}
void orcmp(int x, int y)
{
    if (!(x <= y || y < x))
        unreachable_branch();
}
void range(int var)
{
    if (!(var <= 0 || (unsigned long)(unsigned)(var - 1) < 4294967295U))
        unreachable_branch();
}
