/* A function that calls itself takes no callee inline whose locals make its frame large: each level of
 * the recursion would pay for all of them.  LLVM's limit is the same (recursive-inline-max-stacksize).
 *
 * Why: clang's StmtVisitor::Visit, which calls each kind of node's visitor and is called by them, had
 * the locals of them all, 10 KiB, and a clang that v++ built ran out of stack on an expression that is
 * nested deeply (clang/test/Sema/deep_recursion.c).  The same callee in a function that is not
 * recursive is inlined.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * MATCH: visit: _ZL8exchangeP4Node
 * NO-MATCH: once: _ZL8exchangeP4Node
 */
struct Node {
    Node *left, *right;
    int kind;
};
void fill(int *, Node *);
static int exchange(Node *n)
{
    int values[400];
    fill(values, n);
    return values[n->kind];
}
extern "C" int visit(Node *n)
{
    if (!n)
        return 0;
    if (n->kind > 3)
        return exchange(n) - 3 * visit(n->left);
    return exchange(n) - 3 * visit(n->right);
}
extern "C" int once(Node *n)
{
    return exchange(n) + exchange(n->left);
}
