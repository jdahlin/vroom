// joins: the value that two arms give and one block reads goes through a slot, which promote
// makes the parameter of that block.
// ROW: promote
// AFTER: promote
// CHECK: pick: ^b\d+\(v\d+:i(32|64)\):
// CHECK-NOT: pick: (load|store)
int pick(int c, int a, int b)
{
    return (c ? a + 1 : b - 1) * 3;
}
