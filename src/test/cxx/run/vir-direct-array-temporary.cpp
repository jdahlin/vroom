/* [dcl.init.ref]/5, [class.temporary]: a reference bound to an array
   prvalue, destroyed last element first, at the end of the full-expression
   or of the reference's scope. */
static int log_of_destruction;

struct Item {
    int n;
    ~Item()
    {
        log_of_destruction = log_of_destruction * 10 + n;
    }
};

static int sum(const int (&a)[3])
{
    return a[0] * 100 + a[1] * 10 + a[2];
}

static int items(const Item (&a)[3])
{
    return a[0].n * 100 + a[1].n * 10 + a[2].n;
}

static int extended(int k)
{
    int r;
    {
        const int(&a)[3] = {k, k + 1, k + 2};
        const Item(&b)[2] = {{4}, {5}};
        r = sum(a) + b[0].n + b[1].n;
        if (log_of_destruction)
            return -1;
    }
    return r;
}

int main()
{
    volatile int one = 1;
    if (sum({one, 2, 3}) != 123)
        return 1;
    int got = items({{1}, {2}, {3}});
    if (got != 123 || log_of_destruction != 321)
        return 2;
    log_of_destruction = 0;
    if (extended(one) != 123 + 9 || log_of_destruction != 54)
        return 3;
    return 0;
}
