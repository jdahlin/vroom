// x86-vector-elements (arch/x64/vir/vector-elements.cpp): a 256-bit vector of one value in
// every element, set element by element, is built in registers: an int not known here by a
// broadcast (vpbroadcastd: an x86 operation), a long long by vsplat; then the slot goes.
// ROW: x86-vector-elements
// TARGETS: x64
// AFTER: promote-again
// CHECK: ints: = x86 v\d+, v\d+, \d+$
// CHECK-NOT: ints: slot \$
// CHECK: longs: = vsplat
// CHECK-NOT: longs: slot \$
typedef int v8si __attribute__((vector_size(32)));
typedef long long v4di __attribute__((vector_size(32)));

__attribute__((target("avx2"))) v8si ints(int x)
{
    v8si v = {x, x, x, x, x, x, x, x};
    return v;
}

__attribute__((target("avx2"))) v4di longs(long long x)
{
    v4di v = {x, x, x, x};
    return v;
}
