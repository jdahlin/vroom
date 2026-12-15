// -O1: a store into what malloc just returned does not write memory that existed before the
// call (a parameter's fields), so a later load of the pointer stored there is the pointer: no
// reload between the three stores of a new node. 
// ROW: simplify
// LEVEL: -O1
// STAGE: simplify
// COUNT: link: load.*: 0
// COUNT: append: load.*: 2
// COUNT: join: load.*: 1
void *malloc(unsigned long);
struct n {
    struct n *l, *r;
    int v;
};
void link(struct n *t, int x)
{
    t->l = malloc(24);
    t->l->l = 0;
    t->l->r = 0;
    t->l->v = x;
}
/* the same where the parent is a loop's value (a block parameter) */
void append(struct n *p, int x)
{
    while (p->l)
        p = p->l;
    p->l = malloc(24);
    p->l->l = 0;
    p->l->v = x;
}
/* a join may hand on malloc's own result: the read of x after the store through p stays */
int join(int *q, int c)
{
    int *p = malloc(4);
    int *x = q;

    if (c)
        x = p;
    *x = 3;
    *p = 5;
    return *x;
}
