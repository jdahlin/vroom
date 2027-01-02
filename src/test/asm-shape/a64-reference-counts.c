/* A count in memory that is taken down and tested: ldr, sub, str, cbz; and an element of an array in a record, read and
 * written: one sum of the record and the array's offset.  The index, made by an instruction on a w register, is not
 * extended by another.
 *
 * Why: the store between the compare and the branch made the compare a cset and another compare, and the sum was made for
 * each access (each STORE_FAST of CPython).
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O1 -O2
 * NO-MATCH: drop: \tcset|\tcmp
 * MATCH: drop: \tstr\tw\d+, \[x\d+\]\n\tcbn?z\tw
 * COUNT: exchange: \tadd\tx: 1
 * NO-MATCH: exchange: \tmov\tw(\d+), w\1\n
 * NO-MATCH: steps: \tcset
 */
struct object { unsigned count; void *type; };
struct frame { long head[10]; long locals[16]; };
void dealloc(struct object *);

void drop(struct object *o)
{
    if (--o->count == 0)
        dealloc(o);
}
long exchange(struct frame *f, unsigned at, long value)
{
    long old = f->locals[at >> 4];
    f->locals[at >> 4] = value;
    return old;
}
/* the compare stays where it is, in front of the step that overwrites what it reads */
void steps(long *p, long from, long to, long by)
{
    long next;
    do {
        next = from + by;
        p[from] = by;
    } while (from != to && (from = next, 1));
}
