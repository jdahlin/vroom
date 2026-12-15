// -O1 hoists the symbol addresses of a loop: hoist-loop-constants makes them once in front of it
// (-fhoist-loop-constants is on from -O1; the vectorizer runs from -O2 only).
// ROW: hoist-loop-constants
// TARGETS: x64
// LEVEL: -O1
// STAGE: hoist-loop-constants
// CHECK: add_one: ptradd @b, 0
// CHECK: add_one: ptradd @a, 0
// CHECK-NOT: add_one: load.16
extern float a[32000], b[32000];
void add_one(void)
{
    for (int i = 0; i < 32000; i++)
        a[i] = b[i] + 1.0f;
}
