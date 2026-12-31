/* A value that only one way out of a branch wants in another register moves there in front of the jump.
 *
 * Why: the move stood in a block behind the function, a jump there and one back; 1 % of the jumps of CPython's
 * interpreter.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2 -O3
 * COUNT: f: ^\tjmp\t: 0
 */
struct object {
    long value, tag;
    void (*free)(struct object *);
};
extern void (*tracer)(struct object *);
void before(void);

long f(struct object *p, long n)
{
    if (n > 3) {
        if (tracer)
            tracer(p);
        p->free(p);
    }
    return n;
}
