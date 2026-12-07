// trivial-again: after the second promotion, a block parameter whose
// operands are all one value is that value: the inlined callee's result is
// the constant 42 where main compares it, so no compare of it is left (the
// branches on the constants then fold in condition-merge, after canon).
// ROW: trivial-again
// AFTER: trivial-again
// CHECK-NOT: main: icmp.ne v\d+, 42
// CHECK-NOT: main: icmp.eq v\d+, 42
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
