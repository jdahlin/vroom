// -O1: `!(a < b)` as a branch condition is one compare of the opposite condition, not a compare,
// an xor with 1 and a branch.
// Why: llvm-test-suite McGill/chomp's `if (!equal_data(...))`, an inlined `return i < 0`.
// ROW: simplify
// LEVEL: -O1
// STAGE: simplify
// CHECK-NOT: pick: xor
// CHECK: pick: icmp.sge
int pick(int a, int b)
{
    int less = a < b;
    if (!less)
        return 1;
    return 2;
}
