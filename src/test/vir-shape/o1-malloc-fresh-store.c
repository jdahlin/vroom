// -O1: a store into what malloc just returned does not write memory that existed before the
// call (a parameter's fields), so a later load of the pointer stored there is the pointer: no
// reload between the three stores of a new node. 
// ROW: simplify
// LEVEL: -O1
// STAGE: simplify
// COUNT: link: load.*: 0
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
