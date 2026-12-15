// -O1: the bias of a signed division by two is the sign bit of x, not of the sign bits of x:
// lshr (ashr x, 31), 31 is lshr x, 31 (one shift fewer; clang's `shr $31; add; sar`).
// ROW: simplify
// LEVEL: -O1
// STAGE: simplify
// COUNT: half: ashr.*: 1
int half(int x)
{
    return x / 2;
}
