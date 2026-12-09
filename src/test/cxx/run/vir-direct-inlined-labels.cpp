// [stmt.goto] labels in an always_inline function, each inlining with its
// own, beside a caller's of the same name
/* cxx-run-vflags: -fvir-cxx=only */
__attribute__((always_inline)) inline int sum(int n)
{
    int i = 0, total = 0;
again:
    if (i == n)
        goto done;
    total += ++i;
    goto again;
done:
    return total;
}

__attribute__((noinline)) int twice(int a, int b)
{
    int rounds = 0, total = 0;
again:
    total += sum(a) * 100 + sum(b);
    if (++rounds < 2)
        goto again;
    goto done;
done:
    return total;
}

int main()
{
    return twice(3, 4) != 1220;
}
