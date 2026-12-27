/* cxx-run-flags: -fwrapv */
/* -fwrapv: a sum that overflows wraps round, and no rule may take it for one that does not
   (sema2's lowering marked it so whatever the option said). */
constexpr int most = __INT_MAX__;
constexpr int least = -most - 1;

[[gnu::noinline]] static long widened(int i)
{
    return static_cast<long>(i + 1) * 4;
}
[[gnu::noinline]] static int indexed(const int *p, int i)
{
    return p[i + 1];
}
[[gnu::noinline]] static bool above(int x, int y)
{
    return x + 1 > y;
}
[[gnu::noinline]] static int positive_difference(int x, int y)
{
    x -= y;
    if (x > 0)
        return 1;
    return 0;
}
[[gnu::noinline]] static int product(int x)
{
    return x * 2 / 2;
}

int main()
{
    if (widened(most) != least * 4L || widened(1) != 8)
        return 1;
    const int here = 7;
    if (indexed(&here - least, most) != 7) /* (&here + 2^31 - 2^31) */
        return 2;
    if (above(most, 0) || !above(0, 0))
        return 3;
    if (positive_difference(least, 1) != 1 || positive_difference(most, -1))
        return 4;
    if (product(most) != -1)
        return 5;
    return 0;
}
