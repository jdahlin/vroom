// joins: a walker register two arms write and one block reads goes through a slot, which
// promote makes the parameter of that block.
// ROW: promote
// AFTER: promote
// CHECK: pick: ^b\d+\(v\d+:i64\):
// CHECK-NOT: pick: (load|store)
int pick(int c, int a, int b)
{
    return (c ? a + 1 : b - 1) * 3;
}
