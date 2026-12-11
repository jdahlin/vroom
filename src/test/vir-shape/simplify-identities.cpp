// simplify: what the C walker folded on the AST before C++ was built straight
// to VIR (gcc's shiftopt-1, 20030216-1): a value compared with itself, a
// shift of 0 (and an arithmetic one of -1) by any count, a negated or
// complemented constant, a constant double converted to int.
// ROW: simplify
// STAGE: simplify
// CHECK-NOT: _Z4selfj: icmp
// CHECK-NOT: _Z5zerosj: (shl|lshr|ashr|icmp)
// CHECK-NOT: _Z7all_onei: (ashr|neg|not|icmp)
// CHECK-NOT: _Z9from_one_v: (f2s|icmp)
// CHECK: _Z9from_one_v: ret 1
void link_error();
void self(unsigned x)
{
    if (x >> 0 != x || x << 0 != x)
        link_error();
}
void zeros(unsigned x)
{
    if (0 << x != 0 || 0 >> x != 0 || (int)0 >> x != 0)
        link_error();
}
void all_one(int x)
{
    if (-1 >> x != -1 || ~0 >> x != ~0)
        link_error();
}
const double one = 1.0;
int from_one_()
{
    return (int)one;
}
