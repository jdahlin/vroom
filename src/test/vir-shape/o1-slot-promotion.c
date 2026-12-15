// -O1 runs the SSA rows (promote, simplify, ...) as clang's and GCC's -O1 do: the fields of a
// local record are values, not a slot with a store and a load for each.
// ROW: promote
// LEVEL: -O1
// STAGE: promote
// CHECK-NOT: pair: store
// CHECK-NOT: pair: load
// CHECK: pair: add v\d+, v\d+
struct two {
    int a, b;
};
int pair(int n)
{
    struct two p;
    p.a = n;
    p.b = n * 3;
    return p.a + p.b;
}
