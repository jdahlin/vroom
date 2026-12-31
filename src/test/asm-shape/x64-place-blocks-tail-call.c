/* The second test of an expected `a && b` that an inlined function made a value of is a block of its own (split-conditions);
 * it stands where it runs.  At the end of the function, the allocator took its edge back for a loop's: what lives where
 * the edge goes to lived across the last block's call too, and each call of the function saved registers for it.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -fno-asynchronous-unwind-tables
 * NO-MATCH: object_free: %rbx|%rbp|%r12
 * MATCH: object_free: \tjmp\tto_freepool
 */
struct Pool {
    unsigned count;
    char *free;
};
struct State {
    unsigned long *arenas[64];
    long raw;
};
struct State *state_get(void) __attribute__((const));
void raw_free(struct State *, void *, long, long);
void to_freepool(struct State *, struct Pool *);

static inline int is_ours(const unsigned *range, unsigned offset)
{
    return range[0] != 0 && offset >= range[0];
}

void object_free(struct State *s, void *p, const unsigned *range)
{
    unsigned offset = (unsigned)(unsigned long)p & 0xfffff;
    struct Pool *pool = (struct Pool *)((unsigned long)p & ~0x3fffUL);
    char *last;

    if (offset >= range[1] && !__builtin_expect(is_ours(range, offset), 1)) {
        raw_free(s, p, 0, 0);
        return;
    }
    *(char **)p = last = pool->free;
    pool->free = p;
    if (--pool->count != 0)
        return;
    if (last)
        to_freepool(s, pool);
}
