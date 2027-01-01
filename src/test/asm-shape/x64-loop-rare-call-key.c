/* A hash table's lookup holds what each round compares with in registers, though it calls a comparison where the hashes are
 * equal.
 *
 * Why: seven values live around the loop and a call keeps six registers, so that CPython's dictionary lookup read its key
 * from the stack for each entry it looked at.  Two hashes are seldom equal (vir/branch-prediction.cpp), so the call is
 * rare, and the values are saved around it only; and the key, which is in its slot in front of the loop, is loaded
 * there once, though the blocks around the call have no register left for it (register-allocation/loop-entry.cpp).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2 -O3
 * NO-MATCH: lookup: \tmovq\t[0-9]+\(%rsp\), (%r[a-z0-9]+)\n\tcmpq\t\1,
 * COUNT: lookup: ^\tcallq\tsame: 2
 */
struct entry {
    long hash;
    void *key;
    void *value;
};
struct keys {
    unsigned char log, kind;
    int index[];
};
struct table {
    long used;
    struct keys *keys;
};
int same(void *, const void *, int);
void release(void *);

static inline long compare(struct table *t, struct keys *keys,
                           struct entry *e, const void *key, long hash)
{
    if (e->key == key)
        return 1;
    if (e->hash == hash) {
        int *k = e->key;

        ++*k;
        int r = same(k, key, 2);
        if (--*k == 0)
            release(k);
        if (r < 0)
            return -3;
        return keys == t->keys && e->key == k ? r : -2;
    }
    return 0;
}

long lookup(struct table *t, const void *key, unsigned long hash, void **value)
{
again:;
    struct keys *keys = t->keys;
    struct entry *entries = (struct entry *)&keys->index[1ul << keys->log];
    unsigned long mask = (1ul << keys->kind) - 1, perturb = hash,
                  i = hash & mask;
    long at, found;

    for (;;) {
        at = keys->index[i];
        if (at >= 0) {
            if ((found = compare(t, keys, &entries[at], key, (long)hash)))
                break;
        } else if (at == -1) {
            return -1;
        }
        perturb >>= 5;
        i = mask & (i * 5 + perturb + 1);
        at = keys->index[i];
        if (at >= 0) {
            if ((found = compare(t, keys, &entries[at], key, (long)hash)))
                break;
        } else if (at == -1) {
            return -1;
        }
        perturb >>= 5;
        i = mask & (i * 5 + perturb + 1);
    }
    if (found == -2)
        goto again;
    if (found < 0)
        return found;
    *value = entries[at].value;
    return at;
}
