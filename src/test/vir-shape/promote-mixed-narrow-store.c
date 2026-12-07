// A narrow store into a field promotion keeps mixed (one byte of a char
// array also read whole): its i64 value is truncated after the store, and
// the merge into the field's value must read that truncation, so it goes
// after it.  Before, the merge's ext came first; condition-merge's reordering
// hid it, and without that row to-vir failed with "a value used before its
// definition" (gcc-torture 930123-1; doc/PLAN-vir-passes.md V0).
// ROW: none
// TARGETS: a64
// PASSES: -condition-merge
// AFTER: promote-again
// CHECK: main: = or
void f(int *x) { *x = 0; }
int main(void)
{
    int s, c, x;
    char a[] = "c";

    f(&s);
    a[c = 0] = s == 0 ? (x = 1, 'a') : (x = 2, 'b');
    return a[c] != 'a';
}
