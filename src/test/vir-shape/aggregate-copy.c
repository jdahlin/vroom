// aggregate-copy: a record copied from a slot whose bytes are known is not
// copied: the reads of the copy read the source's values, and both slots go.
// ROW: aggregate-copy
// AFTER: promote-again
// CHECK-NOT: foo: memcpy
// CHECK-NOT: foo: slot \$
typedef struct { int a, b; unsigned c : 1; } S;
S foo(void)
{
    S t = {0, 0, 1};
    S r = t;
    return r;
}
