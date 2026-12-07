// condition-merge: `a > 0 && b > 0` tests both conditions at once (an `or`
// of the two failures), so the branches become one select.
// ROW: condition-merge
// AFTER: if-conversion
// CHECK: both: = or v\d+, v\d+
// CHECK-NOT: both: brif
int both(int a, int b)
{
    if (a > 0 && b > 0)
        return 1;
    return 2;
}
