// dead-params-again: after the second promotion, `x ? e : 0`, whose value an
// inlined empty callee drops, leaves a parameter nothing reads: it goes with
// the branch that fed it.
// ROW: dead-params-again
// CHECK-NOT: a: @e
// CHECK-NOT: a: ^b\d+\(
void abort(void);
int e;
static void b(int *y) { (*y)++; }
static void c(int x, int y)
{
    if (x == y)
        abort();
}
static void d(int f) { (void)f; }
void a(int x, int y)
{
    int f = x ? e : 0;
    int z = y;

    b(&y);
    c(z, y);
    d(f);
}
