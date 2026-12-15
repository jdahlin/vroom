// -O1: a call of the function to itself in tail position is a jump to the start of the function
// (tail-recursion, as clang's tail recursion elimination): no call of descend, depth is a loop.  A
// function whose local escapes to the callee (frame), or whose result is used (sum: not a tail
// call), keeps its calls.
// ROW: tail-recursion
// LEVEL: -O1
// STAGE: tail-recursion
// CHECK-NOT: descend: call @descend
// CHECK: frame: call @frame
// CHECK: sum: call @sum
struct node {
    struct node *next;
    int value;
};
void descend(struct node *n, int key)
{
    if (!n)
        return;
    if (n->value == key)
        return;
    descend(n->next, key);
}
void frame(int *out, int n)
{
    int local = n;
    if (n > 0)
        frame(&local, n - 1);
    *out = local;
}
int sum(int n)
{
    if (n == 0)
        return 0;
    return n + sum(n - 1);
}
