// -O1: a complex local that is copied whole (as two i64 loads) and updated as doubles is still
// promoted: the slot's f64 and i64 stores are one field, the other type bitcast to it, and a
// bitcast of a bitcast is the first value.  No slot is left and no f64 goes through an i64.
// ROW: promote
// LEVEL: -O1
// STAGE: simplify
// CHECK-NOT: step: slot
// COUNT: step: bitcast: 2
double _Complex acc;
double step(double _Complex z, double _Complex c, int n)
{
    for (int i = 0; i < n; i++)
        z = z * z + c;
    acc = z;
    return __real__ z;
}
