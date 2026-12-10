// The simplifier's folds of operations whose constant or repeated operand only promotion
// shows: a value compared with itself, 0 and -1 shifted, 0 shifted either way, a negation
// of a constant and a floating constant converted to an integer.
// ROW: simplify
// STAGE: simplify
// CHECK-NOT: self: icmp
// CHECK-NOT: shifts: ashr
// CHECK-NOT: shifts: shl
// CHECK-NOT: shifts: lshr
// CHECK-NOT: minus_one_of: \bneg 
// CHECK-NOT: converted: f2s
// CHECK-NOT: converted: f2u
int self(int x)
{
    int a = x, b = x;
    return a != b;
}
int shifts(int x)
{
    int zero = 0, minus = -1;
    unsigned u = 0;
    return (zero << x) + (zero >> x) + (minus >> x) + (int)(u >> x);
}
int minus_one_of(void)
{
    int one = 1;
    return -one;
}
int converted(void)
{
    double d = 3.5;
    float f = 2.0f;
    return (int)d + (int)(unsigned)f;
}
