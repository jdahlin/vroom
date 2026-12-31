/* Counting a reference unless the count is negative needs no jump on the way that counts.
 *
 * Why: the two ways meet again, so one has to jump; ours was the usual one, over the 4 bytes of the other.  It is
 * CPython's Py_INCREF with a tag, several times in a bytecode: 2 % of all taken branches in a loop of floats.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2 -O3
 * COUNT: take: ^\tjmp\t: 1
 * NO-MATCH: take: \tjmp\t[^\n]*\n(\.L[^\n]*\n)?\torq\t
 * NO-MATCH: take: movl\t%e[a-z]+, \(%rdi\)\n\tjmp\t
 */
struct object {
    int references;
};
unsigned long take(struct object *p)
{
    unsigned long tagged = (unsigned long)p;

    if (p->references < 0)
        tagged |= 1;
    else
        p->references++;
    return tagged * 3;
}
