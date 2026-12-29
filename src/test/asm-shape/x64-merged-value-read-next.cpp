/* A value merged in two steps and then read stays in its register: it is not stored on each way and loaded back.
 *
 * Why: the length in V8's ElementsAccessorBase<...>::PrependElementIndices, made in four ways, was stored on three
 * of them and read again two instructions later.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * NO-MATCH: pre: \tmov[lq]\t%\w+, (\d*\(%rsp\))\n(?:\.LBB.*\n)?\tmov[lq]\t\1, 
 */
struct Object {
    int length, flags, kind;
    unsigned long size;
};
unsigned long element_size(Object *);
unsigned long slow_length(Object *, bool *);
long key(void *isolate, unsigned long);
static inline unsigned long variable_length(Object *o)
{
    bool out_of_bounds = false;
    if (o->flags & 4)
        return 0;
    if (o->flags & 3)
        return slow_length(o, &out_of_bounds);
    return o->size / element_size(o);
}
static inline unsigned long full_length(Object *o)
{
    if (o->kind == 2120)
        return static_cast<unsigned long>(o->length);
    return variable_length(o);
}
extern "C" unsigned pre(void *isolate, Object **object, long *out, long **keys, int convert, unsigned n)
{
    unsigned long count = full_length(*object);
    unsigned at = 0;
    for (unsigned long i = 0; i < count; i++) {
        Object *o = *object;
        unsigned long l = variable_length(o);
        if (i >= l)
            continue;
        if (at >= n)
            break;
        out[at++] = convert ? key(isolate, i) : static_cast<long>(i) * 2;
    }
    keys[0][1] = at;
    return at;
}
