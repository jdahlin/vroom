// vector-elements: a vector built in a slot element by element is built in
// registers (vsplat, vinsert); the slot goes.
// ROW: vector-elements
// AFTER: promote-again
// CHECK: bar: vinsert
// CHECK-NOT: bar: slot \$
typedef long long v2di __attribute__((vector_size(16)));
int cnt;
v2di bar(void)
{
    v2di v = {cnt, cnt + 1};
    return v;
}
