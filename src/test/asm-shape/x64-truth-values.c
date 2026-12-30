/* The last test of `a && b` is the value returned, no branch to a 1 and a 0; a truth value that is tested again is one
 * test; and a way that ends in a return without a frame returns, it does not jump to another's.
 *
 * Why: CPython's PyIndex_Check is `p != 0 && p->nb_index != 0`, and asked for in each subscript.  The 0 was shared by
 * both tests, so no diamond was seen, and `!has(flag)` was made to a number and compared with 1.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2 -O3
 * COUNT: check: ^\tj: 1
 * COUNT: check: ^\tsetne\t: 1
 * COUNT: check: ^\tretq: 2
 * COUNT: either: ^\tj: 2
 * COUNT: either: ^\tsete\t: 1
 * COUNT: module: ^\ttest[bwlq]\t: 1
 * COUNT: module: ^\t(set[a-z]+|cmp[bwlq])\t: 0
 */
struct numbers {
    long pad[4];
    void *index;
};
struct type {
    long references;
    struct numbers *numbers;
    unsigned long flags;
    void *module;
};
struct object {
    long references;
    struct type *type;
};
int check(struct object *p)
{
    struct numbers *n = p->type->numbers;
    return n != 0 && n->index != 0;
}
int either(int a, int b, int c)
{
    return a == 3 || b == 4 || c == 5;
}
static inline int has(struct type *t, unsigned long flag)
{
    unsigned long flags;
    flags = __atomic_load_n(&t->flags, __ATOMIC_RELAXED);
    return (flags & flag) != 0;
}
void error(void);
void *module(struct type *t)
{
    if (!has(t, 1ul << 9)) {
        error();
        return 0;
    }
    return t->module;
}
