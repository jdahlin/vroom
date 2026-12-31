/* Bit-fields assigned one after another take one load, one mask and one store of their word (vir/pass/field-masks,
   overwritten-stores): every field keeps its own bits, whatever is stored to the ones around it, and a read or a call
   in between sees what was stored so far. */
#include <stdio.h>

struct state {
    unsigned interned : 2, kind : 3, compact : 1, ascii : 1, ready : 1, rest : 24;
};
struct object {
    long count, length;
    struct state state;
};
struct wide {
    long long a : 7, b : 30, c : 3, d : 20;
    unsigned long long e : 4;
};
struct closed {
    int a : 5, b : 11, c : 16;
};

#define NOINLINE __attribute__((noinline))

NOINLINE void all_but_rest(struct object *p, int kind, int ascii)
{
    p->state.interned = 0;
    p->state.kind = kind;
    p->state.compact = 1;
    p->state.ascii = ascii;
    p->state.ready = 0;
}
NOINLINE void same_field_twice(struct object *p, int x, int y)
{
    p->state.kind = x;
    p->state.ready = 1;
    p->state.kind = y;
}
NOINLINE unsigned read_between(struct object *p, int x)
{
    p->state.kind = x;
    unsigned seen = p->state.kind + p->state.interned;
    p->state.interned = 3;
    return seen + p->state.kind;
}
NOINLINE long read_beside(struct object *p, int x)
{
    p->state.kind = x;
    long n = p->length;
    p->state.interned = 1;
    return n;
}
NOINLINE unsigned read_through_another(struct object *p, unsigned *q, int x)
{
    p->state.kind = x;
    unsigned seen = *q;
    p->state.kind = 1;
    return seen;
}
NOINLINE void wide_fields(struct wide *p, long long x, int y)
{
    p->a = x;
    p->c = 2;
    p->b = y;
    p->e = x;
    p->d = -1;
}
NOINLINE void signed_fields(struct closed *p, int x)
{
    p->a = -3;
    p->b = x;
    p->c = x >> 3;
}
NOINLINE void whole(struct state *p, int a, int b)
{
    p->interned = a, p->kind = b, p->compact = a, p->ascii = b, p->ready = 1, p->rest = a * b;
}
NOINLINE unsigned mixed(unsigned x, unsigned long y, unsigned z)
{
    unsigned long r = x & 0xffff00ffu;
    r |= (y & 7) << 8;
    r &= ~0x7000ul;
    r |= z & 0x3000;
    r = (unsigned)r & ~0x4100u; /* cuts what was put in */
    return r | 0x80000000u;
}
NOINLINE void last_part_wins(int *p, short *q, int x)
{
    p[3] = x;
    q[1] = 5;
    p[3] = x + 1;
    p[5] = x;
    ((short *)p)[10] = 7; /* a part: the first store stays */
}

static void show(const char *name, const struct object *p)
{
    printf("%s: %ld %ld | %u %u %u %u %u %u\n", name, p->count, p->length, p->state.interned, p->state.kind,
           p->state.compact, p->state.ascii, p->state.ready, p->state.rest);
}

int main(void)
{
    for (int i = 0; i < 2; i++) {
        struct object o = {5, 6, {3, 7, i, 0, 1, 0xabcdef}};
        all_but_rest(&o, 10 + i, 2 + i);
        show("all_but_rest", &o);
        same_field_twice(&o, 7, 9 + i);
        show("same_field_twice", &o);
        unsigned r = read_between(&o, 5 + i);
        printf("%u ", r), show("read_between", &o);
        long n = read_beside(&o, 2 + i);
        printf("%ld ", n), show("read_beside", &o);
        r = read_through_another(&o, (unsigned *)&o.state, 6 + i);
        printf("%#x ", r), show("read_through_another", &o);
    }
    for (long long x = -9; x < 1000; x = x * 7 + 100) {
        struct wide w = {-1, 1, -1, 5, 9};
        wide_fields(&w, x, (int)x * 1000);
        printf("wide %d %d %d %d %d\n", (int)w.a, (int)w.b, (int)w.c, (int)w.d, (int)w.e);
        struct closed c = {1, 2, 3};
        signed_fields(&c, (int)x);
        printf("signed %d %d %d\n", c.a, c.b, c.c);
        struct state s = {0};
        whole(&s, (int)x, (int)x + 5);
        printf("whole %u %u %u %u %u %u\n", s.interned, s.kind, s.compact, s.ascii, s.ready, s.rest);
        printf("mixed %#x\n", mixed((unsigned)x * 77777u, x, ~x));
    }
    int a[6] = {0};
    short b[2] = {0};
    last_part_wins(a, b, 0x12345678);
    printf("%#x %d %#x\n", a[3], b[1], a[5]);
    return 0;
}
