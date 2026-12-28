// address-clone: `ptradd @sym, 0`, a symbol address that -fhoist-loop-constants made once in
// front of the scalar loop after the vector one, is not cloned into each use (a lea of the symbol
// in every round): the loop's addresses are the hoisted pointers plus the offset.
// ROW: none
// TARGETS: x64
// STAGE: address-clone
// CHECK: add_one: ptradd @b, 0
// CHECK: add_one: ptradd @a, 0
// CHECK: add_one: ext.4s v\d\d+
// CHECK-NEXT: add_one: mul v\d+, 4
// CHECK-NEXT: add_one: ptradd v\d+, v\d+
float a[32000], b[32000];
void add_one(int count)
{
    for (int i = 0; i < count; i++)
        a[i] = b[i] + 1.0f;
}
