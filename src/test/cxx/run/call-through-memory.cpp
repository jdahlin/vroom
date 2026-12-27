/* cxx-run-flags: -fexceptions */
/* Calls and tail calls whose function's address is read by the call: the arguments' moves must
   not write what the address is made of, and a store before the call must not be seen. */
struct Hooks {
    long tag;
    int (*run)(Hooks *, int);
};
using Hook = int (*)(Hooks *, int);

static int add(Hooks *h, int i)
{
    return static_cast<int>(h->tag) + i;
}
static int sub(Hooks *h, int i)
{
    return static_cast<int>(h->tag) - i;
}
static int raise(Hooks *, int i)
{
    throw i;
}

struct Base {
    int k = 5;
    virtual int one(int a, int b)
    {
        return a * 10 + b + k;
    }
    virtual int six(int a, int b, int c, int d, int e)
    {
        return a + 2 * b + 3 * c + 4 * d + 5 * e + k;
    }
    virtual ~Base() = default;
};
struct Derived : Base {
    int one(int a, int b) override
    {
        return a * 100 + b + k;
    }
};

[[gnu::noinline]] static int swapped(int b, int a, Base *p)
{
    return p->one(a, b);
}
[[gnu::noinline]] static int rotated(int e, int d, int c, int b, int a, Base *p)
{
    return p->six(a, b, c, d, e) + 1;
}
[[gnu::noinline]] static int store_between(Hooks *h, Hook other)
{
    Hook run = h->run;
    h->run = other;
    return run(h, 3) + 1;
}
[[gnu::noinline]] static int table_call(Hook *table, long k, Hooks *h)
{
    return table[k](h, static_cast<int>(k));
}
[[gnu::noinline]] static int table_kept(Hook *table, long k, Hooks *h)
{
    return table[k](h, static_cast<int>(k)) + static_cast<int>(k);
}
[[gnu::noinline]] static int tail_after_call(Hooks *h, int i)
{
    int first = h->run(h, i);
    return h->run(h, first);
}
[[gnu::noinline]] static int guarded(Hooks *h)
{
    try {
        return h->run(h, 7);
    } catch (int i) {
        return i + 100;
    }
}

int main()
{
    Derived derived;
    Base base;
    Hooks hooks{40, add};
    Hook table[3] = {add, sub, raise};

    if (swapped(1, 2, &derived) != 206 || swapped(1, 2, &base) != 26)
        return 1;
    if (rotated(5, 4, 3, 2, 1, &base) != 61)
        return 2;
    if (store_between(&hooks, sub) != 44 || hooks.run != sub)
        return 3;
    if (table_call(table, 1, &hooks) != 39 || table_kept(table, 1, &hooks) != 40)
        return 4;
    if (tail_after_call(&hooks, 10) != 10)
        return 5;
    if (guarded(&hooks) != 33)
        return 6;
    hooks.run = raise;
    if (guarded(&hooks) != 107)
        return 7;
    return 0;
}
