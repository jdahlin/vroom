/* An operation on memory whose result is only stored and compared with 0 is one instruction, whose flags the compare is.
 *
 * Why: a reference count's `if (--o->references == 0) free(o)` was a load, a subtraction, a store and a branch.
 * CPython's interpreter has one or two in each operation, clang's `decl (%rdi); je`.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2 -O3
 * COUNT: release: ^\tsubl\t\$1, \(%rdi\)$: 1
 * COUNT: release: ^\t(movl|testl|cmpl)\t: 0
 * COUNT: less: ^\tsubq\t%rsi, \(%rdi\)$: 1
 * COUNT: less: ^\ttestq\t: 0
 * COUNT: mask: ^\tandq\t\$-8, \(%rdi\)$: 1
 * COUNT: below: ^\tsubl\t\$3, \(%rdi\)$: 1
 * COUNT: below: ^\tjn?s\t: 1
 * COUNT: at_most: ^\t(testl|cmpl)\t: 1
 */
struct object {
    unsigned references;
};
extern void object_free(void *);
void release(struct object *o)
{
    if (--o->references == 0)
        object_free(o);
}
void less(long *p, long k)
{
    if ((*p -= k) == 0)
        object_free(p);
}
void mask(long *p)
{
    if ((*p &= ~7) == 0)
        object_free(p);
}
void below(int *p)
{
    if ((*p -= 3) < 0)
        object_free(p);
}
/* (no flag alone says it, where the subtraction may overflow) */
void at_most(int *p)
{
    if ((*p -= 3) <= 0)
        object_free(p);
}
