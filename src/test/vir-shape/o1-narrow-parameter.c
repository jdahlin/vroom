// -O1: a counter that a recursive call turned into a loop is passed as a 64-bit register and
// read as a 32-bit value; the loop's parameter is an i32, so each round passes it as it is (no
// widening and narrowing again).
// Why: llvm-test-suite Stanford/Treesort's Insert at -O1, 1.20x clang's instructions.
// ROW: narrow-parameters
// LEVEL: -O1
// STAGE: simplify-narrowed
// CHECK: walk: b1\(v\d+:i32, v\d+:ptr\)
// CHECK-NOT: walk: ext.4u
struct node {
    struct node *left, *right;
    int val;
};
void walk(int n, struct node *t)
{
    if (n > t->val) {
        if (t->left)
            walk(n, t->left);
    } else if (n < t->val) {
        if (t->right)
            walk(n, t->right);
    }
}
