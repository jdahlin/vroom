/* A caller too large for more copies still takes a callee about the size of the call, one that calls something itself
 * too: the call it saves is the common way.
 *
 * Why: CPython's interpreter is above the 40,000 instructions a caller may grow to, and 1,200 calls of
 * PyStackRef_CLOSE were left in it, one or two in each operation: 12 to 20 % of its cycles.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O3
 * COUNT: large: call.*release: 0
 */
struct object {
    int references;
};
extern void object_free(struct object *);
static inline void release(struct object *o)
{
    if ((unsigned long)o & 1)
        return;
    if (--o->references == 0)
        object_free(o);
}
#define FOUR(n) release(p[n]), release(p[n + 1]), release(p[n + 2]), release(p[n + 3]);
#define SIXTEEN(n) FOUR(n) FOUR(n + 4) FOUR(n + 8) FOUR(n + 12)
#define EACH(n) SIXTEEN(n) SIXTEEN(n + 16) SIXTEEN(n + 32) SIXTEEN(n + 48)
#define MANY(n) EACH(n) EACH(n + 64) EACH(n + 128) EACH(n + 192)
#define MOST(n) MANY(n) MANY(n + 256) MANY(n + 512) MANY(n + 768)
void large(struct object **p)
{
    MOST(0)
    MOST(1024)
    MOST(2048)
}
