// `n / d` and `n % d` divide once: the remainder is n - n / d * d (Misc-C++/bigfib).
// ROW: constant-division
// TARGETS: x64 a64
// LEVEL: -O1
// STAGE: constant-division
// COUNT: digit: v\d+:i64 = umulhi.*: 1
// COUNT: both: v\d+:i32 = sdiv.*: 1
// CHECK-NOT: both: srem
unsigned long digit(unsigned long n, unsigned long *rest)
{
    *rest = n / 1000000000;
    return n % 1000000000;
}
int both(int a, int b, int *rest)
{
    *rest = a % b;
    return a / b;
}
