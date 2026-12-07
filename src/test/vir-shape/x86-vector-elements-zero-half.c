// x86-vector-elements (arch/x64/vir/vector-elements.cpp): a 256-bit vector whose first 64 bits
// are left to the initializer's zero fill and the rest stored: the scan that picks the blocks to
// rebuild counts the zero-filled half as the build does, so the vector is blended in registers
// and the slot goes.
// ROW: x86-vector-elements
// TARGETS: x64
// AFTER: promote-again
// CHECK: upper: = x86 v\d+, v\d+, \d+$
// CHECK-NOT: upper: slot \$
typedef long long v4di __attribute__((vector_size(32)));

__attribute__((target("avx2"))) v4di upper(long long a, long long b, long long c)
{
    v4di v = {0, a, b, c};
    return v;
}
