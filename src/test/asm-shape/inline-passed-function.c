/* A function whose address is passed to an inlined one is inlined there like one that is called by name.
 *
 * Why: the parameter is in a slot when calls are inlined, and its value is known only when the slot is promoted.  CPython
 * releases references so (`_Py_DECREF_SPECIALIZED(op, _PyFloat_ExactDealloc)`): 3.7 of nbody's 38 million calls.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2 -O3
 * NO-MATCH: release: destroy
 * NO-MATCH: twice: destroy
 */
struct node {
    struct node *next;
    long count;
    struct node *list;
};
extern struct node pool[4];
long probe(long);

void destroy(struct node *p)
{
    struct node *q = &pool[probe(1) & 3];
    p->next = q->list;
    q->list = p;
    q->count++;
}

static inline void drop(struct node *p, void (*end)(struct node *))
{
    if (--p->count == 0)
        end(p);
}

static inline void drop_both(struct node *p, struct node *q,
                             void (*end)(struct node *))
{
    drop(p, end);
    drop(q, end);
}

void release(struct node *p) { drop(p, destroy); }

void twice(struct node *p, struct node *q) { drop_both(p, q, destroy); }
