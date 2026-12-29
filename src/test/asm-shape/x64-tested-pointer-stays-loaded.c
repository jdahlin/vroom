/* A pointer that is tested and then read through is loaded into a register.
 *
 * Why: the first turn of the loop reads `ptradd p, 0`, which is no instruction: its readers read
 * p's register.  The load of p was taken for one that dies at that sum, went into the test as
 * cmpq $0, items(%rip), and the read behind the test used a register that nothing had written
 * (PostgreSQL's test_tidstore crashed).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2 -O3
 * NO-TEXT: walk: cmpq\t\$0, items
 * TEXT: walk: movq\titems\(%rip\), %
 */
struct tid {
    short high, low, position;
};
static struct {
    struct tid *all;
    int count;
} items;
_Noreturn void fail(void);
void use(int i);

static void check(const struct tid *p)
{
    _Bool is_valid = p && p->position;
    if (!is_valid)
        fail();
}

void walk(void)
{
    for (int i = 0; i < items.count; i++) {
        check(&items.all[i]);
        use(i);
    }
}
void set(struct tid *p, int n)
{
    items.all = p;
    items.count = n;
}
