/* A loop that calls, in either arm of a branch, keeps what it changes in the registers that a call keeps; what it only
 * reads, once a round, waits in the frame.
 *
 * Why: in V8's ElementsAccessorBase<...>::PrependElementIndices the arguments of the function held those registers, and
 * the index and the count of each round were stored and read again around every call: 92 frame accesses, clang's code 26.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2
 * COUNT: pre: \(%rsp\): 0..13
 * NO-MATCH: pre: addq\t\$1, %rdx
 */
struct Object {
    int length;
    int flags;
};
unsigned long length(Object *);
unsigned long slow_length(Object *, bool *);
long key(void *isolate, unsigned long);
extern "C" unsigned pre(void *isolate, Object **object, long *out, long **keys, int convert, unsigned n,
                        unsigned long count)
{
    unsigned at = 0;
    for (unsigned long i = 0; i < count; i++) {
        Object *o = *object;
        bool t = false;
        unsigned long l = o->flags & 1 ? slow_length(o, &t) : length(o);
        if (i >= l)
            continue;
        if (at >= n)
            break;
        long k = convert ? key(isolate, i) : static_cast<long>(i) * 2;
        out[at++] = k;
    }
    keys[0][1] = at;
    return at;
}
