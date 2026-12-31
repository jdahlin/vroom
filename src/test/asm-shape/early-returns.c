/* A way that is done at once makes no frame, also where the function's ways join to return a value.
 *
 * Why: the return was in a block that every way jumped to, on both sides of the point where the work begins, so the
 * frame was made at the entry.  CPython's PyType_GetModuleByDef pushed five registers to answer from two loads.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2 -O3
 * MATCH: known: ^[^\n]*\n(\.L[^\n]*\n|\t\.[^\n]*\n)*\tcmpq\t[^\n]*\n\tj(e|ne)\t
 * MATCH: search: ^[^\n]*\n(\.L[^\n]*\n|\t\.[^\n]*\n)*\tcmpq\t[^\n]*\n\tj(e|ne)\t
 */
struct type {
    long flags;
    void *module;
    long count;
    struct type *bases[4];
};
void *slow(struct type *, void *);
void note(void *, long);
void *known(struct type *t, void *wanted)
{
    if (t->module == wanted)
        return t;
    note(t, 1);
    void *r = slow(t, wanted);
    note(r, 3);
    return r;
}
void *search(struct type *t, void *wanted)
{
    if (t->module == wanted)
        return t;
    for (long i = 0; i < t->count; i++) {
        void *r = slow(t->bases[i], wanted);
        if (r)
            return r;
    }
    note(t, 0);
    return 0;
}
