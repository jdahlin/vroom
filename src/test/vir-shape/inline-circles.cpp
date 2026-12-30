// Functions that call each other in a circle are not inlined into one another, whatever their size: each copy would
// bring the next call with it, and the program would only grow.  What is outside the circle is inlined into it.
// ROW: none
// CHECK: even: call @odd
// CHECK-NOT: even: call @(even|before)
// CHECK: odd: call @even
// CHECK-NOT: odd: call @(odd|before)
extern "C" int odd(unsigned n);
static inline unsigned before(unsigned n) { return n - 1; }
extern "C" int even(unsigned n)
{
    if (!n)
        return 1;
    return odd(before(n)) + 1;
}
extern "C" int odd(unsigned n)
{
    if (!n)
        return 0;
    return even(before(n)) + 2;
}
