// hoist-loop-addresses: &d[i][1], which the inner loop does not change, is made in front of it, not
// in each of its rounds.  (gcc-torture's pr91137 on parameters, so that vir-equiv can compare it.)
// ROW: hoist-loop-addresses
// TARGETS: x64
// STAGE: hoist-loop-addresses
// CHECK: columns: ptradd v0, v\d+
// CHECK-NEXT: columns: br b\d+
// CHECK-NEXT: columns: b\d+:
// CHECK-NEXT: columns: ptradd v0, v\d+
// CHECK-NEXT: columns: br b\d+
void columns(int (*d)[70], int *c, unsigned b, int rows)
{
    for (int i = 0; i < rows; i++) {
        if (b)
            c[i] = 0;
        for (int l = 0; l < 70; l++)
            d[i][1] = d[l][i];
    }
}
