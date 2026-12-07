// trivial-again: after the second promotion, a block parameter whose
// operands are all one value is that value; the branches on the inlined
// callee's constant results fold and the abort goes.
// ROW: trivial-again
// CHECK-NOT: main: brif 0:i32
// CHECK-NOT: main: call @abort
__attribute__((noipa)) int foo(int x, int *y)
{
    int a = 0;
    if (x < 0)
        a = *y;
    return a;
}
int main(void)
{
    int a = 42;
    if (foo(0, 0) != 0 || foo(1, 0) != 0)
        __builtin_abort();
    if (foo(-1, &a) != 42 || foo(-42, &a) != 42)
        __builtin_abort();
    return 0;
}
