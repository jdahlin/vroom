/* A frame address kept in the frame itself (a local table of pointers) does
 * not stop a sibling call, but one loaded back from that table and passed on
 * does: the callee would read a frame that is gone. */
#define NOINLINE __attribute__((noinline))

static NOINLINE long clobber_and_read(const long *p)
{
    volatile long pad[64];
    for (int i = 0; i < 64; i++)
        pad[i] = -1;
    return *p + pad[3] + 1;
}

/* the address goes through the table to the callee: a call, not a jump */
static NOINLINE long passed_on(long v)
{
    long x = v;
    const long *table[2] = {&x, &x};
    return clobber_and_read(table[v & 1]);
}

static NOINLINE long count_down(long n, long acc);

/* the table only selects what is changed here: the call may be a jump (the
 * one cxx/run/sibling-calls-references needs at depth); either way right */
static NOINLINE long through_table(long n, long acc)
{
    long a = n, b = acc;
    long *table[2] = {&a, &b};
    *table[n & 1] += 2; /* (one of them: acc + 2 either way) */
    return count_down(n, b + (a - n));
}

static NOINLINE long count_down(long n, long acc)
{
    if (n <= 0)
        return acc;
    return through_table(n - 1, acc + 1);
}

int main(void)
{
    if (passed_on(41) != 41)
        return 1;
    if (passed_on(40) != 40)
        return 2;
    if (count_down(3000, 0) <= 0)
        return 3;
    return 0;
}
