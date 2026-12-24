/* Counters compared before or after their step, at the values where an order or the wrapped sum
   goes wrong: 0, 1, -1 and the ends of the type. */
extern "C" int printf(const char *, ...);

template <class T> [[gnu::noinline]] int down_nonzero(T n, int limit)
{
    int rounds = 0;
    while (n-- && rounds < limit)
        rounds++;
    return rounds;
}
template <class T> [[gnu::noinline]] int down_positive(T n, int limit)
{
    int rounds = 0;
    while (n-- > 0 && rounds < limit)
        rounds++;
    return rounds;
}
template <class T> [[gnu::noinline]] int up_to_zero(T n, int limit)
{
    int rounds = 0;
    while (n++ != 0 && rounds < limit)
        rounds++;
    return rounds;
}
template <class T> [[gnu::noinline]] int up_below_ten(T n, int limit)
{
    int rounds = 0;
    while (n++ < 10 && rounds < limit)
        rounds++;
    return rounds;
}
template <class T> [[gnu::noinline]] int by_four(T n, int limit)
{
    int rounds = 0;
    for (; n >= 4 && rounds < limit; n -= 4)
        rounds++;
    return rounds * 100 + (int)(n & 7);
}
[[gnu::noinline]] unsigned *fill(unsigned *to, unsigned v, int n)
{
    while (n-- > 0)
        *to++ = v;
    return to;
}
/* the flags of the step itself */
template <class T> [[gnu::noinline]] int step_sign(T a, T b)
{
    T up = a + 1, down = b - 1;
    int r = 0;
    if (up < 0)
        r |= 1;
    if (down >= 0)
        r |= 2;
    if (up == 0)
        r |= 4;
    if (down != 0)
        r |= 8;
    if (down == -1)
        r |= 16;
    return r;
}
/* wrapping: 0x7fffffff + 1 is negative, and the overflow flag set */
[[gnu::noinline]] int wrapped_sign(unsigned a)
{
    int up = (int)(a + 1u);
    if (up < 0)
        return 1;
    return 0;
}
[[gnu::noinline]] int wrapped_down(unsigned a)
{
    int down = (int)(a - 1u);
    if (down >= 0)
        return 1;
    return 0;
}

template <class T> void all(const char *name, T low, T high)
{
    T values[] = {0, 1, 2, 9, 10, 11, (T)-1, (T)-2, low, high, (T)(low + 1), (T)(high - 1)};
    for (int i = 0; i < 12; i++) {
        T v = values[i];
        bool top = v >= (T)(high - 50); /* (a signed counter may not wrap) */
        bool bottom = v <= (T)(low + 50) && low < 0;
        printf("%s %d:", name, i);
        if (!bottom)
            printf(" %d %d", down_nonzero(v, 40), down_positive(v, 40));
        if (!top || low == 0)
            printf(" %d %d", up_to_zero(v, 40), up_below_ten(v, 40));
        printf(" %d", by_four(v, 40));
        if (!top && !bottom)
            printf(" %d", step_sign(v, v));
        printf("\n");
    }
}

int main()
{
    all<int>("int", -2147483647 - 1, 2147483647);
    all<unsigned>("unsigned", 0u, 4294967295u);
    all<long long>("long", -9223372036854775807ll - 1, 9223372036854775807ll);
    all<unsigned long long>("size", 0ull, ~0ull);
    unsigned data[9] = {};
    printf("%d", (int)(fill(data, 7, 5) - data));
    printf(" %d", (int)(fill(data, 8, 0) - data));
    printf(" %d", (int)(fill(data, 9, -3) - data));
    for (int i = 0; i < 9; i++)
        printf(" %u", data[i]);
    printf("\n%d %d %d %d\n", wrapped_sign(0x7fffffffu), wrapped_sign(0xffffffffu),
           wrapped_down(0x80000000u), wrapped_down(0u));
}
