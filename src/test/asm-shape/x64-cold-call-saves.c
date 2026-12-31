/* A call that rarely runs saves the registers that live across it itself, and one that is a jump needs no
 * frame: the usual way through the function pushes and pops nothing.  Where the usual way has a frame for its
 * own calls, that one serves the rare calls too.
 *
 * Why: CPython's _PyObject_Malloc calls only where a pool is full, and 6 of the 27 instructions of its usual
 * way saved registers for that; GCC's has two.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2 -O3
 * COUNT: take: ^\t(push|pop)q\t: 0
 * COUNT: take: ^\t(sub|add)q\t\$8, %rsp$: 2
 * MATCH: take: \tretq\n[^#]*callq\tgrow
 * MATCH: first_or_all: jmp\tfirst(@PLT)?\n[^#]*\tpushq
 * NO-MATCH: framed: \tsubq\t\$[0-9]+, %rsp[^#]*callq\tfree_object[^#]*\taddq[^#]*\tsubq
 */
struct pool {
    unsigned used;
    void **free;
    struct pool *next;
};
struct state {
    struct pool *pools[32];
    long large;
};
void *grow(unsigned long);
void free_object(void *);
int first(int, int);
int next(int, int);

void *take(struct state *s, unsigned long n)
{
    if (__builtin_expect(n > 512, 0)) {
        void *p = grow(n);

        if (p)
            s->large++;
        return p;
    }
    struct pool *p = s->pools[(n - 1) >> 4];
    void **block = p->free;

    p->used++;
    p->free = *block;
    return block;
}

int first_or_all(int n, int m)
{
    if (!n)
        return first(m, n);
    int r = next(n, m);

    r += next(r, n);
    return r + first(r, m) * n;
}

long framed(int *a, int *b, long n)
{
    if (__builtin_expect(--*a == 0, 0))
        free_object(a);
    if (__builtin_expect(--*b == 0, 0))
        free_object(b);
    return next((int)n, 3) + n;
}
