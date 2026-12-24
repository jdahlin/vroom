// vector-elements: a vector built in a slot element by element is built in
// registers (vsplat, vinsert); the slot goes.
// ROW: vector-elements
// AFTER: promote-again
// CHECK: bar: vsplat
// CHECK-NOT: bar: slot \$
// (elements of 4 and 8 bytes are pair-loads' too, one value in all of them is merge-slot-stores':
// different ones of 2 bytes are this row's alone)
typedef short v8hi __attribute__((vector_size(16)));
int cnt, other;
v8hi bar(void)
{
    short c = cnt, d = other;
    v8hi v = {c, d, c, c, d, c, c, d};
    return v;
}
