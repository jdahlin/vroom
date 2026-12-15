// Three pointers a loop advances each round are made from its counter, so that the counter is the
// loop's one induction (TSVC's s1351): no pointer parameter is left, the loop adds 4 to one offset.
// ROW: pointer-inductions
// TARGETS: x64
// LEVEL: -O1
// STAGE: dead-params-again
// CHECK: sum_walk: add v[0-9]+, 4
// CHECK-NOT: sum_walk: b1\(v[0-9]+:i64, v[0-9]+:ptr
extern float a[32000], b[32000], c[32000];
void sum_walk(void)
{
    float *A = a, *B = b, *C = c;
    for (int i = 0; i < 32000; i++) {
        *A = *B + *C;
        A++;
        B++;
        C++;
    }
}
