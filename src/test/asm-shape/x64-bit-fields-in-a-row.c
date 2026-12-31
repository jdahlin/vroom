/* Bit-fields assigned one after another: their word is loaded, masked and stored once.
 *
 * Why: CPython's PyUnicode_New sets five fields of a string's state, and stored it five times.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2 -O3
 * COUNT: set: %e..?, 32\(%rdi\)$: 1
 * COUNT: set: \$-[0-9]+: 1
 * COUNT: twice: 32\(%rdi\)$: 1
 */
struct object {
    long count, length, hash, more;
    struct {
        unsigned interned : 2, kind : 3, compact : 1, ascii : 1, ready : 1, rest : 24;
    } state;
};

void set(struct object *p, int kind, int ascii)
{
    p->state.interned = 0;
    p->state.kind = kind;
    p->state.compact = 1;
    p->state.ascii = ascii;
    p->state.ready = 0;
}

void twice(int *p, int x, int y)
{
    p[8] = x;
    p[8] = y;
}
