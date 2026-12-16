// debug values (PLAN-debuginfo D5b): with -g each named local gets a record
// at each assignment and the loop parameters carry the variables.
// ROW: none
// STAGE: trivial-promoted
// FLAGS: -g
// CHECK: sum: dbg \d+ = v\d+
// the loop header's parameter is recorded at its block's top
// CHECK: sum: ^b1\(v3:i32, v4:i32\):
// CHECK-NEXT: sum: ^\s+dbg \d+ = v3$
// CHECK: sum: ^\s+dbg \d+ = v4$
// CHECK-NOT: sum: dbg \d+ = mem
int sum(const int *a, int n)
{
    int s = 0;
    for (int i = 0; i < n; i++)
        s += a[i];
    return s;
}
