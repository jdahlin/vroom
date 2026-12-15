/* A loop header's parameters take the registers the entry's arguments were moved to: the two
 * values the loop calls across stay in rbx and rbp where the entry put them, with no
 * three-move exchange (movq %rbx, %rax; movq %rbp, %rbx; movq %rax, %rbp) before the loop.
 *
 * Why: llvm-test-suite Stanford/Treesort's Insert, 1.13x clang's instructions at -O1.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * TEXT: insert: movl\t%edi, %ebp\n\tmovl\t16\(%rbx\), %eax
 */
struct node {
    struct node *left, *right;
    int val;
};
void *malloc(unsigned long);
static void create(struct node **t, int n)
{
    *t = malloc(sizeof(struct node));
    (*t)->left = 0;
    (*t)->right = 0;
    (*t)->val = n;
}
void insert(int n, struct node *t)
{
    if (n > t->val) {
        if (t->left == 0)
            create(&t->left, n);
        else
            insert(n, t->left);
    } else if (n < t->val) {
        if (t->right == 0)
            create(&t->right, n);
        else
            insert(n, t->right);
    }
}
