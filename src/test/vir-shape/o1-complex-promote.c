// -O1: a complex local that is copied whole and updated as doubles is still promoted.  No slot is
// left and no f64 goes through an i64: what __muldc3 returns is made in the variable, with no copy
// of it between (test/vir has the copies of two i64, whose bitcasts of bitcasts are the first value).
// ROW: promote
// LEVEL: -O1
// STAGE: simplify
// CHECK-NOT: step: slot
// COUNT: step: bitcast: 0
double _Complex acc;
double step(double _Complex z, double _Complex c, int n)
{
    for (int i = 0; i < n; i++)
        z = z * z + c;
    acc = z;
    return __real__ z;
}
