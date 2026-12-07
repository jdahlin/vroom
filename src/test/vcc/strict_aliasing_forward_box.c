/* vcc-flags: -fstrict-aliasing */
/* -fstrict-aliasing: VIR's load forwarding (vir/pass/simplify/load-forwarding.cpp) skips a
   store of another alias tag, and must not skip one that may write the bytes.  The pointer
   is parked in a local struct an inlined callee takes the address of, so the loads only
   meet after promote-again, in the VIR simplifier.  Each function loads, stores through
   another lvalue that aliases it (tag 0 or the same tag), loads again: the second load must
   see the store. */
#include <stdio.h>

struct box {
    unsigned *p;
};

union pun {
    unsigned u;
    float f;
};

static inline unsigned get(struct box *b) { return b->p[1]; }

__attribute__((noinline)) unsigned through_char(unsigned *p, unsigned char *c)
{
    struct box b = {p};
    unsigned a = get(&b);
    *c = 0x55;
    return a + get(&b);
}

struct union_box {
    union pun *p;
};

static inline unsigned get_member(struct union_box *b) { return b->p->u; }

/* a declared union object, read and written through its members: the float member's store
   writes the bytes the unsigned member's loads read */
__attribute__((noinline)) unsigned through_union(union pun *u, union pun *w)
{
    struct union_box b = {u};
    unsigned a = get_member(&b);
    w->f = 2.0f;
    return a + get_member(&b);
}

__attribute__((noinline)) unsigned through_same(unsigned *p, int *q)
{
    struct box b = {p};
    unsigned a = get(&b);
    *q = -1; /* the signed variant: the same tag */
    return a + get(&b);
}

__attribute__((noinline)) unsigned through_array(unsigned *p, unsigned char *c, int n)
{
    struct box b = {p};
    unsigned a = get(&b);
    if (n)
        *c = 0x7f;
    return a + get(&b);
}

/* other tags: the store cannot write the loads' bytes, the result is the same either way */
__attribute__((noinline)) unsigned through_short(unsigned *p, short *q)
{
    struct box b = {p};
    unsigned a = get(&b);
    *q = 5;
    return a + get(&b);
}

int main(void)
{
    unsigned x[2] = {1, 1};
    union pun u;
    short s = 0;

    printf("%x\n", through_char(x, (unsigned char *)&x[1]));
    x[1] = 1;
    u.u = 0;
    printf("%x\n", through_union(&u, &u));
    printf("%x\n", through_same(x, (int *)&x[1]));
    x[1] = 1;
    printf("%x\n", through_array(x, (unsigned char *)&x[1], 1));
    x[1] = 1;
    printf("%x\n", through_short(x, &s));
    return 0;
}
