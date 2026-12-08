// debug values (PLAN-debuginfo D5b): with -g each named local gets a record
// at each assignment and the loop parameters carry the variables.
// ROW: none
// FLAGS: -g
// CHECK: sum: dbg \d+ = v\d+
// the loop header's parameter is recorded at its block's top
// CHECK: sum: ^b\d+\(v\d+:
// CHECK-NEXT: sum: ^\s+dbg \d+ = v\d+
// CHECK-NOT: sum: dbg \d+ = mem
int sum(const int *a, int n)
{
    int s = 0;
    for (int i = 0; i < n; i++)
        s += a[i];
    return s;
}
