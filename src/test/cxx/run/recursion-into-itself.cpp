// Small functions whose calls of themselves are copied into them: with a variable whose address goes down, with
// what each level destroys, by another function between, and as the argument of a call of itself.
extern "C" int printf(const char *, ...);

static int destroyed;

struct Counted {
    int value;
    ~Counted() { destroyed += value; }
};

static int moves(int disks, int from, int to, int via)
{
    if (!disks)
        return 0;
    return moves(disks - 1, from, via, to) * 3 + from - to +
           moves(disks - 1, via, to, from);
}

static int ackermann(int m, int n)
{
    if (!m)
        return n + 1;
    if (!n)
        return ackermann(m - 1, 1);
    return ackermann(m - 1, ackermann(m, n - 1));
}

static unsigned own_variable(int depth, unsigned *above)
{
    unsigned mine = depth + *above;
    if (depth > 0) {
        unsigned below = own_variable(depth - 1, &mine);
        *above += mine;
        return below + own_variable(depth - 2, above);
    }
    *above -= 1;
    return mine;
}

static int with_destructor(int depth)
{
    Counted counted = {depth};
    if (depth <= 0)
        return 1;
    return with_destructor(depth - 1) + 2 * with_destructor(depth - 2);
}

static int odd(int n);
static int even(int n)
{
    return n == 0 ? 1 : odd(n - 1) + (n > 3 ? even(n - 4) : 0);
}
static int odd(int n)
{
    return n == 0 ? 0 : even(n - 1);
}

static long long chain(long long n)
{
    if (n == 0)
        return 0;
    return chain(n - 1) ^ (n * 7);
}

int main()
{
    unsigned top = 2;
    printf("%d %d\n", moves(10, 0, 1, 2), ackermann(2, 9));
    const unsigned sum = own_variable(9, &top);
    printf("%u %u\n", sum, top);
    printf("%d ", with_destructor(11));
    printf("%d\n", destroyed);
    printf("%d %lld\n", even(30), chain(20000));
}
