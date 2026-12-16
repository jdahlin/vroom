// delete-loops: a loop that ends, has no effect and computes nothing read after it goes, as
// clang's loop-deletion.  What stays: an effect (a volatile load, asm, a store), a value read
// after the loop, and a loop not proven to end.
// ROW: delete-loops
// STAGE: delete-loops
// CHECK-NOT: empty_constant: brif
// CHECK-NOT: empty_parameter: brif
// CHECK-NOT: empty_down: brif
// CHECK-NOT: empty_do_while: brif
// CHECK-NOT: dead_sum: brif
// CHECK-NOT: dead_load: brif
// CHECK-NOT: dead_nest: brif
// CHECK: keep_volatile: brif
// CHECK: keep_asm: brif
// CHECK: keep_store: brif
// CHECK: keep_result: brif
// CHECK: keep_unsigned_wrap: brif
// CHECK: keep_stride: brif
// CHECK: keep_inclusive: brif
extern volatile int vg;
extern int g;
void empty_constant(void)
{
    for (int i = 0; i < 1000000; ++i)
        ;
}
void empty_parameter(int n)
{
    for (int i = 0; i < n; ++i)
        ;
}
void empty_down(long n)
{
    while (n > 0)
        --n;
}
void empty_do_while(int n)
{
    int i = 0;
    do
        ++i;
    while (i < n);
}
void dead_sum(int n)
{
    int s = 0;
    for (int i = 0; i < n; ++i)
        s += i * i;
}
void dead_load(const int *p, int n)
{
    for (int i = 0; i < n; ++i)
        (void)p[i];
}
void dead_nest(int n)
{
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < i; ++j)
            ;
}
void keep_volatile(int n)
{
    for (int i = 0; i < n; ++i)
        (void)vg;
}
void keep_asm(int n)
{
    for (int i = 0; i < n; ++i)
        __asm__ volatile("");
}
void keep_store(int n)
{
    for (int i = 0; i < n; ++i)
        g = i;
}
int keep_result(int n)
{
    int i;
    for (i = 0; i < n; ++i)
        ;
    return i;
}
/* i != n in steps of 2 may never hold */
void keep_unsigned_wrap(unsigned n)
{
    for (unsigned i = 0; i != n; i += 2)
        ;
}
void keep_stride(unsigned i, unsigned n)
{
    while (i != n)
        i += 4;
}
/* n may be UINT_MAX */
void keep_inclusive(unsigned n)
{
    for (unsigned i = 0; i <= n; ++i)
        ;
}
