/* VIR x86-64 SysV ABI for empty (NO_CLASS) structs, 16-byte SSEUP vector
 * structs, and 32-byte-aligned in-memory structs. */
int printf(const char *, ...);
#ifdef __x86_64__

struct tok12 {
    int a, b, c;
};

__attribute__((noinline)) static struct tok12 make_tok12(int x)
{
    struct tok12 t = {x, x + 1, x + 2};
    return t;
}

__attribute__((noinline)) static int sum_tok12(struct tok12 t)
{
    return t.a * 100 + t.b * 10 + t.c;
}

struct empty {
};

typedef int i32x4 __attribute__((vector_size(16)));
struct vec16 {
    i32x4 v;
};

struct align32 {
    int a[8];
} __attribute__((aligned(32)));

__attribute__((noinline)) static int take_empty(int a, struct empty e, int b)
{
    (void)e;
    return a * 10 + b;
}

__attribute__((noinline)) static struct empty ret_empty(int x, int *out)
{
    struct empty e = {};
    *out = x + 7;
    return e;
}

__attribute__((noinline)) static struct vec16 add_vec16(struct vec16 a,
                                                        struct vec16 b)
{
    struct vec16 r;
    r.v = a.v + b.v;
    return r;
}

__attribute__((noinline)) static struct align32 make_align32(int base)
{
    struct align32 r;
    for (int i = 0; i < 8; i++)
        r.a[i] = base + i * 3;
    return r;
}

__attribute__((noinline)) static int sum_align32(struct align32 x)
{
    int s = 0;
    for (int i = 0; i < 8; i++)
        s += x.a[i];
    return s;
}

int main(void)
{
    struct empty e = {};
    int out = 0;
    (void)ret_empty(5, &out);
    printf("%d %d\n", take_empty(3, e, 4), out);

    struct vec16 a = {{1, 2, 3, 4}}, b = {{10, 20, 30, 40}};
    struct vec16 c = add_vec16(a, b);
    printf("%d %d %d %d\n", c.v[0], c.v[1], c.v[2], c.v[3]);

    struct align32 m = make_align32(2);
    printf("%d\n", sum_align32(m));

    struct tok12 t = make_tok12(3);
    printf("%d\n", sum_tok12(t));
    return 0;
}
#else
int main(void) { return 0; }
#endif
