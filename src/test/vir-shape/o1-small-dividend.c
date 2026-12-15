// -O1: a masked value divided by a constant above the mask has a zero quotient, so
// `x - (x / 100000) * 100000` is x and the multiply-high sequence of the division is gone.
// Why: llvm-test-suite Stanford/Treesort's `temp - (temp / 100000L) * 100000L` of a 16-bit random
// number: clang knows the bits, we ran a multiply, shifts and a second multiply per number.
// ROW: simplify
// LEVEL: -O1
// STAGE: simplify
// CHECK-NOT: rand_value: smulhi
long seed;

int rand_value(void)
{
    long temp;

    seed = (seed * 1309L + 13849L) & 65535L;
    temp = (int)seed;
    return (int)(temp - (temp / 100000L) * 100000L - 50000L);
}
