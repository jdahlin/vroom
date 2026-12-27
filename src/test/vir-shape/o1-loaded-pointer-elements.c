// -O1: the elements of an array whose address a record holds.  The pointer and the sizes, read for
// each element, are read once: a first test in front of the loop makes the body one that
// runs, which lets its loads go there.  What is loaded with a pointer type is a pointer in VIR, so that the
// index's part the loop does not change goes to the base, and the element is one access.
// Misc/himenobmtxpa's MR(mt, n, r, c, d) is that.
// ROW: guard-loops
// TARGETS: x64
// LEVEL: -O1
// STAGE: loop-bases
// CHECK: sum: = load\.4u
// CHECK: sum: ptradd v[0-9]+, v
// CHECK-NEXT: sum: br b[0-9]+\(0x0p\+0, 0\)
// COUNT: sum: load\.8 v: 1
struct matrix {
    float *m;
    int columns;
};

float sum(struct matrix *a, int row, int n)
{
    float s = 0;

    for (int i = 0; i < n; i++)
        s += a->m[row * a->columns + i];
    return s;
}
