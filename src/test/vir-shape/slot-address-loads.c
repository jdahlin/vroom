// slot-address-loads: a load through select($a, $b) loads each slot's value
// and selects between them, so both slots can be promoted.
// ROW: slot-address-loads
// AFTER: if-conversion
// CHECK: f: select v\d+, 0x1p\+1, 0x1\.8p\+1
// CHECK-NOT: f: slot \$
float f(int c)
{
    float a = 2.0f, b = 3.0f;
    float *p = c ? &a : &b;
    return *p;
}
