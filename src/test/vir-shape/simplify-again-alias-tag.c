// The VIR simplifier's load forwarding (SPEC-vir.md 7.2): promote-again removes the slot of
// `b`, which puts the second load of p[1] in view of the first; the store of a short between
// them has another alias tag than the int loads, so it does not write their bytes and the
// second load is the first.  With -fno-strict-aliasing the store has tag 0 and may write
// them: both loads stay.
// ROW: simplify-again
// STAGE: simplify-again
// WITHOUT: -fno-strict-aliasing
// COUNT: f: load\.4u: 1
struct box {
    int *p;
};
static inline int get(struct box *b) { return b->p[1]; }
int f(int *p, short **from)
{
    struct box b = {p};
    short *q = *from; /* (an address from memory, which may be b's where a parameter's is not) */
    int a = get(&b);
    *q = 5;
    return a + get(&b);
}
