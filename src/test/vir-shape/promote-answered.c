// promote-answered: a variable whose address only a question's closed way took is a value.
// ROW: promote-answered
// TARGETS: x64 a64
// STAGE: promote-answered
// CHECK-NOT: escapes: slot
extern void shown(int *);
int escapes(int x)
{
    int sum = x + 1;
    if (__builtin_constant_p(x))
        shown(&sum);
    return sum * x;
}
