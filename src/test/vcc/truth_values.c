/* `&&` and `||` as values whose last test is the value, their opposites, and returns on each way
   (vir/pass/if-conversion.cpp truth_convert, vir/pass/early-returns.cpp) */
int printf(const char *, ...);

struct numbers { long pad; void *index; };
struct object { struct numbers *numbers; double weight; int tag; };

__attribute__((noinline)) static int both(struct object *p) { return p && p->numbers && p->numbers->index; }
__attribute__((noinline)) static int not_both(struct object *p) { return !(p && p->numbers && p->numbers->index); }
__attribute__((noinline)) static int either(int a, int b, int c) { return a == 3 || b == 4 || c == 5; }
__attribute__((noinline)) static int neither(int a, int b, int c) { return !(a == 3 || b == 4 || c == 5); }
__attribute__((noinline)) static int bits(int a, int b) { return a && (b & 6); }
__attribute__((noinline)) static int raw(int a, int b) { return a && b; }
__attribute__((noinline)) static int heavy(struct object *p, double w) { return p && p->weight < w; }
__attribute__((noinline)) static int not_heavy(struct object *p, double w) { return !(p && p->weight < w); }

static int calls;
__attribute__((noinline)) static long slow(long a, long b) { calls++; return a * b; }
__attribute__((noinline)) static long chain(struct object *p, long a, long b)
{
    long r = 0;
    if (!p)
        return a;
    if (p->tag == 1)
        r = b;
    else if (p->tag == 2)
        r = slow(a, b);
    else {
        r = slow(b, a + 1);
        if (r > 50)
            r = slow(r, 2) + p->tag;
        else if (r < 0)
            return -1;
    }
    return r;
}
struct pair { long a, b; };
__attribute__((noinline)) static struct pair two(struct object *p, long a, long b)
{
    struct pair r = {a, b};
    if (p->tag == 1)
        return r;
    r.a = slow(b, a);
    if (p->tag == 2)
        r.b = slow(r.a, a);
    return r;
}
__attribute__((noinline)) static double real(struct object *p, double w)
{
    if (p->tag == 1)
        return w;
    return slow(2, 3) + p->weight;
}

int main(void)
{
    struct numbers full = {0, &full}, empty = {0, 0};
    struct object o[] = {{&full, 1.5, 1}, {&empty, 0.0 / 0.0, 2}, {0, 9, 3}, {&full, -3, -4}};
    struct object *p[] = {&o[0], &o[1], &o[2], &o[3], 0};

    for (int i = 0; i < 5; i++)
        printf("%d %d %d %d\n", both(p[i]), not_both(p[i]), heavy(p[i], 2), not_heavy(p[i], 2));
    for (int i = 0; i < 16; i++)
        printf("%d %d %d %d\n", either(i & 3, i >> 2 & 7, i & 7), neither(i & 3, i >> 2 & 7, i & 7), bits(i & 1, i), raw(i & 3, i >> 2));
    for (int i = 0; i < 5; i++)
        printf("%ld %ld\n", chain(p[i], 7, 9), chain(p[i], 3, -5));
    for (int i = 0; i < 4; i++) {
        struct pair r = two(p[i], 4, 6);
        printf("%ld %ld %d\n", r.a, r.b, (int)real(p[i], 5) == (i == 0 ? 5 : i == 1 ? (int)real(p[i], 5) : 6 + (int)o[i].weight));
    }
    printf("%d\n", calls);
    return 0;
}
