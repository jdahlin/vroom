// vector-elements: a vector built in a slot element by element is built in
// registers (vsplat, vinsert); the slot goes.
// ROW: vector-elements
// AFTER: promote-again
// CHECK: bar: vsplat
// CHECK-NOT: bar: slot \$
// (elements of 4 and 8 bytes are pair-loads' too: of 2 they are this row's alone)
typedef short v8hi __attribute__((vector_size(16)));
int cnt;
v8hi bar(void)
{
    short c = cnt;
    v8hi v = {c, c, c, c, c, c, c, c};
    return v;
}
