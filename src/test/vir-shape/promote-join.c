// promote (the row on VIR after canon, which replaced the builder's pre-IR
// promotion): a record field written on both sides of a branch and read at
// the join becomes a block parameter; the slot and its stores go.
// ROW: promote
// AFTER: promote
// CHECK-NOT: pick: slot \$
// CHECK: pick: b\d+\(v\d+:i64\):
struct pair { long a, b; };
long pick(long n, long m)
{
    struct pair p;
    if (n > m)
        p.a = n;
    else
        p.a = m;
    p.b = 1;
    return p.a + p.b;
}
