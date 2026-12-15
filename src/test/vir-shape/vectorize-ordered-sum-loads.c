// vectorize: a float sum that must keep the scalar loop's rounding order, over a loop that stores
// nothing, reads each lane with a scalar load (the add then takes it from memory) in place of a
// vector load and an extract of every lane.
// ROW: vectorize
// TARGETS: x64
// STAGE: dead-params
// CHECK: sum: ptradd v\d+, 12
// CHECK: sum: fadd v\d+, v\d+
// CHECK-NOT: sum: vextract
// CHECK-NOT: sum: f32x4 = load
float a[32000];
float sum(void)
{
    float s = 0;
    for (int i = 0; i < 32000; i++)
        s += a[i];
    return s;
}
