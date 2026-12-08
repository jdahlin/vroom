// promote: a local array used only with constant indices is promoted on VIR,
// so a read of a[K] after a constant store is that constant (the walker's
// known values, which did this while walking, were removed).
// ROW: promote
// AFTER: promote
// CHECK-NOT: pick: slot \$
// CHECK-NOT: pick: load
void touch(void);
int pick(int n)
{
    int a[3];
    a[0] = 5;
    a[1] = n;
    touch();
    if (a[0] == 5)
        a[2] = a[1];
    else
        a[2] = 7;
    return a[2] + a[0];
}
