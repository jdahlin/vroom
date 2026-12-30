// fill-loops: a loop over [p, end) by a pointer of four bytes a step ends by
// passing end only where addresses do not wrap round: -fwrapv-pointer keeps
// the loop, and without it the loop is a memset (the first function tells the
// pass still sees such a loop: its index has one step of 1).
// ROW: none
// TARGETS: x64 a64
// LEVEL: -O1
// FLAGS: -fwrapv-pointer
// STAGE: redundant-extensions
// CHECK-NOT: by_pointer: call
// COUNT: by_index: call @memset: 1
void by_pointer(int *p, int *end)
{
    for (; p < end; p++)
        *p = 0;
}
void by_index(int *p, unsigned long n)
{
    for (unsigned long i = 0; i < n; i++)
        p[i] = 0;
}
