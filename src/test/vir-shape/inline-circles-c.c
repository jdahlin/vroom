// As inline-circles.cpp: C's functions are inlined by the same inliner, from the VIR they are saved as.
// ROW: none
// CHECK: even: call @odd
// CHECK-NOT: even: call @(even|before)
// CHECK: odd: call @even
// CHECK-NOT: odd: call @(odd|before)
int odd(unsigned n);
static unsigned before(unsigned n) { return n - 1; }
int even(unsigned n)
{
    if (!n)
        return 1;
    return odd(before(n)) + 1;
}
int odd(unsigned n)
{
    if (!n)
        return 0;
    return even(before(n)) + 2;
}
