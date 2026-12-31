/* Two references dropped, as CPython's interpreter does in most bytecodes: the calls that free an object stand
 * behind the return, and what lives across them is saved there, not on the way that everything takes.
 *
 * Why: "not the last reference" jumped over each call, and `t` moved to a callee-saved register on every way,
 * out to a block of its own behind the function and back.  GCC's code has the same shape.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2 -O3
 * COUNT: step: ^\tcallq\tdealloc: 2
 * NO-MATCH: step: dealloc[^#]*\tretq
 * COUNT: step: ^\tjmp\t: 2
 */
struct object {
    int references;
    long value;
};
void dealloc(struct object *);
struct object *make(long);

static inline void drop(struct object *p)
{
    if ((unsigned long)p & 1)
        return;
    if (--p->references == 0)
        dealloc(p);
}

long step(struct object **stack, struct object *a, struct object *b, long k)
{
    struct object *r = make(a->value + b->value);
    long t = k * 3 + r->value;

    drop(a);
    drop(b);
    stack[-1] = r;
    stack[2] = (struct object *)t;
    return t + k;
}
