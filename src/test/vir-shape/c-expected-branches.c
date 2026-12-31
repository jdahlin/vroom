// C's __builtin_expect marks the branches of the condition it stands around, through !, && and ||: an
// `a && b` that holds has both, one that does not says nothing of a.  The walker branched on the
// condition itself and forgot what was expected of it.
// ROW: none
// STAGE: canon
// CHECK: both: brif v\d+, b\d+, b\d+ likely
// CHECK-NOT: both: brif v\d+, b\d+, b\d+( unlikely)?$
// CHECK: either: brif v\d+, b\d+, b\d+ unlikely
// CHECK-NOT: either: brif v\d+, b\d+, b\d+( likely)?$
// CHECK: not_both: brif v\d+, b\d+, b\d+$
// CHECK: not_both: brif v\d+, b\d+, b\d+ unlikely
// CHECK: value: brif v\d+, b\d+, b\d+ (un)?likely
// CHECK-NOT: unknown: likely
#define LIKELY(x) __builtin_expect(!!(x), 1)
#define UNLIKELY(x) __builtin_expect(!!(x), 0)
extern int f(int);
void both(int x, int y)
{
    if (LIKELY(x && y))
        f(1);
}
void either(int x, int y)
{
    if (UNLIKELY(x || y))
        f(1);
}
void not_both(int x, int y)
{
    if (LIKELY(!(x && y)))
        f(1);
}
int value(int x, int y)
{
    return UNLIKELY(x == y) ? f(x) : f(y + 1);
}
void unknown(int x, int y)
{
    if (__builtin_expect(x, y))
        f(1);
}
