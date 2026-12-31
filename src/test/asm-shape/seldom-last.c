/* What a branch seldom goes to stands behind the function's return: a way for a null pointer, an error (a negative
 * result), also when two of them share the return.  The usual way takes no jump.
 *
 * Why: such ways stood where the source has them, and the usual one jumped over each: CPython took 20 % more jumps
 * than GCC's build of it, which guesses in the same way (vir/branch-prediction.cpp).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * LEVEL: -O2
 * MATCH: guarded: call\S*\s+use(.|\n)*ret(.|\n)*call\S*\s+fail
 * NO-MATCH: guarded: jmp(.|\n)*ret(.|\n)*call\S*\s+fail
 * MATCH: counts: ret(.|\n)*call\S*\s+fail
 */
struct object {
    struct object *next;
    int count;
};
int use(struct object *);
void fail(int);

int guarded(struct object *o)
{
    if (!o->next) {
        fail(1);
        return -1;
    }
    if (use(o->next) < 0) {
        fail(2);
        return -1;
    }
    o->count = 3;
    return 0;
}

int counts(struct object *o)
{
    int n = 0;
    for (; o; o = o->next) {
        if (use(o) < 0) {
            fail(n);
            return -1;
        }
        n++;
    }
    return n;
}
