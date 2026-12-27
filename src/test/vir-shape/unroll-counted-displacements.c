// The rounds that unroll-counted copies read p[i + 1] ...: the 1 is the access's displacement
// (address-offsets, run again behind it), where it was an addition of its own in each round.
// (arm64 has no address of two registers and a number.)
// TARGETS: x64
// ROW: address-offsets-unrolled
// STAGE: address-offsets-unrolled
// CHECK: hash: ptradd v\d+, 1$
// CHECK-NEXT: hash: load\.1u
// CHECK: hash: ptradd v\d+, 3$
// CHECK-NEXT: hash: load\.1u
unsigned long hash(const unsigned char *p, long n)
{
    unsigned long h = 14695981039346656037ul;
    for (long i = 0; i < n; i++)
        h = (h ^ p[i]) * 1099511628211ul;
    return h;
}
