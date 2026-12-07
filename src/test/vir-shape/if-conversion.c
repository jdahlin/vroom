// if-conversion: a diamond that only picks a value becomes a select.
// ROW: if-conversion
// CHECK: max: select
// CHECK-NOT: max: brif
int max(int a, int b)
{
    int m;
    if (a > b)
        m = a;
    else
        m = b;
    return m;
}
