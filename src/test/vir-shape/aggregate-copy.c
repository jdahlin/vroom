// aggregate-copy: a record copied from a slot whose bytes are known is not
// copied: the zero fill and the field are written where the copy goes, and both
// slots go.  (Of more than 64 bytes: slot-copies takes a smaller one by its fields.)
// ROW: aggregate-copy
// AFTER: promote-again
// CHECK-NOT: foo: memcpy
// CHECK-NOT: foo: slot \$
typedef struct { int a, b; unsigned c : 1; long rest[12]; } S;
S foo(void)
{
    S t = {0, 0, 1, {0}};
    S r = t;
    return r;
}
