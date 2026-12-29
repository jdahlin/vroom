/* [ext:gnu_attributes]: a pure or const function whose result is an object in memory, or whose
   parameter is the caller's object, does write memory: LLVM's `APFloat maxnum(...)` is declared
   pure, and its calls went, nothing reading their result. */
struct Number {
    int value;
    int *copies;
    Number(int v, int *c) : value(v), copies(c) {}
    Number(const Number &other) : value(other.value), copies(other.copies)
    {
        ++*copies;
    }
    ~Number() { value = -1; }
};
struct Wide {
    long a, b, c, d;
};

__attribute__((pure)) Number larger(const Number &a, const Number &b);
__attribute__((const)) Wide wide(long x);
__attribute__((const)) long sum(Wide w);

static int destroyed;
struct Counter {
    int n;
    Counter(int i) : n(i) {}
    ~Counter() { destroyed += n; }
};
__attribute__((pure)) int next(Counter c);

[[gnu::noinline]] int chosen(const Number &a, const Number &b)
{
    return larger(a, b).value;
}
[[gnu::noinline]] Number returned(const Number &a, const Number &b)
{
    return larger(a, b);
}
[[gnu::noinline]] long through(long x)
{
    Wide w = wide(x);
    w.a += 1;
    return sum(w);
}
[[gnu::noinline]] int counted(int x) { return next(Counter(x)); }

int main()
{
    int copies = 0;
    Number one(1, &copies), two(2, &copies);
    if (chosen(one, two) != 2)
        return 1;
    if (returned(two, one).value != 2)
        return 2;
    if (through(3) != 3 + 1 + 4 + 5 + 6)
        return 3;
    if (counted(4) != 5 || destroyed != 5)
        return 4;
    return 0;
}

[[gnu::noinline]] Number larger(const Number &a, const Number &b)
{
    return a.value < b.value ? b : a;
}
[[gnu::noinline]] Wide wide(long x) { return {x, x + 1, x + 2, x + 3}; }
[[gnu::noinline]] long sum(Wide w) { return w.a + w.b + w.c + w.d; }
[[gnu::noinline]] int next(Counter c) { return ++c.n; }
