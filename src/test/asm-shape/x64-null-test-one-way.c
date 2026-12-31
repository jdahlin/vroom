/* A pointer that one way into its null test read through is tested on the other way only.
 *
 * Why: CPython's _PyObject_Malloc takes a block off a pool's list and reads the next one through it, then
 * tests what it took for null, as its other ways may have found nothing.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2 -O3
 * COUNT: take: ^\ttestq\t: 1
 */
struct block {
    struct block *next;
};
struct pool {
    struct block *free;
    long used;
};

struct block *slow(struct pool *);
void *other(long);

void *take(struct pool *p, long n)
{
    struct block *b;

    if (n < 512) {
        b = p->free;
        p->free = b->next;
        p->used++;
    } else {
        b = slow(p);
    }
    if (b)
        return b;
    return other(n);
}
