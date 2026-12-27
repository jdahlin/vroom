// A loop that stores one repeated byte to consecutive addresses is a memset, one that copies to
// an array of its own a memcpy, and nothing of the loop is left (Shootout/sieve): the library
// moves 32 bytes and more at a time.  Two pointers that may overlap stay a loop, and so does
// everything in memset itself and with -ffreestanding.
// ROW: none
// TARGETS: x64 a64
// LEVEL: -O1
// STAGE: redundant-extensions
// COUNT: sieve: call @memset: 1
// CHECK-NOT: sieve: store
// COUNT: zeros: call @memset: 1
// CHECK-NOT: zeros: store
// COUNT: copy: call @memcpy: 1
// CHECK-NOT: copy: store
// CHECK-NOT: overlap: call
// CHECK-NOT: memset: call
static char flags[8193];
int flag(int i)
{
    return flags[i];
}
void sieve(void)
{
    for (int i = 2; i <= 8192; i++)
        flags[i] = 1;
}
void zeros(int *p, long n)
{
    for (long i = 0; i < n; i++)
        p[i] = 0;
}
void use(int *);
void copy(int *p, int n)
{
    int t[100];
    for (int i = 0; i < n; i++)
        t[i] = p[i];
    use(t);
}
void overlap(int *p, int *q, int n)
{
    for (int i = 0; i < n; i++)
        p[i] = q[i];
}
void *memset(void *p, int c, unsigned long n)
{
    for (unsigned long i = 0; i < n; i++)
        ((char *)p)[i] = c;
    return p;
}
