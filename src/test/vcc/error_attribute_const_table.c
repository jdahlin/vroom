/* A read of an element of a const global table at a constant index folds to its initializer, as clang -O2 does:
   qemu's device_class_set_props (if (props[N - 1].name == NULL) qemu_build_not_reached()) and tables of integers. */
void bad(void) __attribute__((error("code path is reachable")));
/* (as qemu: only an optimizing build removes the call, so only that one makes it) */
#ifdef __OPTIMIZE__
#define CHECK(condition) do { if (condition) bad(); } while (0)
#else
#define CHECK(condition) ((void)0)
#endif

typedef struct {
    const char *name;
    int type;
    struct { int lo, hi; } range;
} Prop;

static const Prop props[] = {
    { "a", 1, { 10, 20 } },
    { "b", 2, { 30, 40 } },
    { .name = "c", .range.hi = 7 },
};
static const int primes[] = { 2, 3, 5, 7, 11 };
extern int sink(const Prop *p, unsigned long n);

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

int main(void)
{
    unsigned long n = COUNT(props);

    CHECK(props[n - 1].name == 0);
    CHECK(props[0].type != 1 || props[1].range.hi != 40);
    CHECK(props[2].type != 0 || props[2].range.lo != 0 || props[2].range.hi != 7);
    CHECK(primes[COUNT(primes) - 1] != 11 || primes[2] != 5);
    return sink(props, n) != 3 + 1 + 2 + 40 + 7 + 11 + 5;
}

int sink(const Prop *p, unsigned long n)
{
    volatile int total = 0;

    for (unsigned long i = 0; i < n; i++)
        total += p[i].name != 0;
    total += p[0].type + p[1].type + p[1].range.hi + p[2].range.hi + primes[4] + primes[2];
    return total;
}
