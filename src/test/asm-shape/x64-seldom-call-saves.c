/* A call that is seldom made, by the guesses of vir/branch-prediction.cpp, saves what lives across it itself: the usual
 * way has no frame, though nothing says that the call's block is cold.
 *
 * Why: CPython's PyLong_AsLongAndOverflow pushed three registers on each call for one of an object that is no int, and
 * ran twice the instructions of GCC's.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * LEVEL: -O2
 * NO-MATCH: converted: push(.|\n)*call\S*\s+index_of
 * MATCH: converted: ret(.|\n)*call\S*\s+index_of
 * MATCH: usual: push\S*\s+%rbx
 */
struct object {
    long count, kind, value;
};
struct object *index_of(struct object *);

long converted(struct object *o, int *overflow)
{
    *overflow = 0;
    if (!(o->kind & 256)) {
        o = index_of(o);
        if (!o)
            return -1;
        *overflow = 2;
    }
    return o->value * 3;
}

/* made on every way: a frame has it */
long usual(struct object *o)
{
    return index_of(o)->value + o->count;
}
