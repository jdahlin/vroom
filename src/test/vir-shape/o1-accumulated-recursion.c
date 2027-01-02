// `return x + f(y)` goes to the start of the function with the sum so far in one more parameter,
// as clang's tail recursion elimination: half the calls of fib (Shootout/fib2), all of length's.
// An int's result is extended and cut again on the way out.
// ROW: tail-recursion-again
// TARGETS: x64 a64
// LEVEL: -O1
// STAGE: tail-recursion-again
// COUNT: fib: .* = call @fib .*: 1
// COUNT: length: .* = call @length .*: 0
// COUNT: ackermann: .* = call @ackermann .*: 1
unsigned long fib(unsigned long n)
{
    if (n < 2)
        return 1;
    return fib(n - 2) + fib(n - 1);
}
int length(int **p)
{
    if (!p)
        return 0;
    int rest = length((int **)*p); /* (in a slot, before the slots are values) */
    return 1 + rest;
}
int ackermann(int m, int n)
{
    if (m == 0)
        return n + 1;
    if (n == 0)
        return ackermann(m - 1, 1);
    return ackermann(m - 1, ackermann(m, n - 1));
}
