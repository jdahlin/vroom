// Small loops that run several rounds at a time: every number of rounds up to 40, each kind of
// counter and test, counts next to the ends of the type, where the bound of the unrolled loop
// would wrap, and steps that never meet the bound.
extern "C" int printf(const char *, ...);

typedef unsigned long long u64;

__attribute__((noinline)) static u64 up(int from, int to)
{
    u64 h = 1;
    for (int i = from; i < to; i++)
        h = h * 31 + (unsigned)i;
    return h;
}
__attribute__((noinline)) static u64 up_to(long long from, long long to)
{
    u64 h = 1;
    for (long long i = from; i <= to; i += 3)
        h = h * 31 + (u64)i;
    return h;
}
__attribute__((noinline)) static u64 down(int from, int to)
{
    u64 h = 1;
    for (int i = from; i > to; i -= 2)
        h = h * 31 + (unsigned)i;
    return h;
}
__attribute__((noinline)) static u64 above(unsigned from, unsigned to)
{
    u64 h = 1;
    for (unsigned i = from; i >= to; i -= 5)
        h = h * 31 + i;
    return h;
}
__attribute__((noinline)) static u64 below(unsigned char from, unsigned to)
{
    u64 h = 1;
    for (unsigned i = from; i < to; i += 7)
        h = h * 31 + i;
    return h;
}
__attribute__((noinline)) static u64 unlike(unsigned from, unsigned to)
{
    u64 h = 1;
    for (unsigned i = from; i != to; i++)
        h = h * 31 + i;
    return h;
}
// 3 * 0xaaaaaaab is 1: a round that steps by 3 meets any end, after going round
__attribute__((noinline)) static u64 around(unsigned from, unsigned rounds)
{
    u64 h = 1;
    const unsigned to = from + rounds * 3u;
    for (unsigned i = from; i != to; i += 3)
        h = h * 31 + i;
    return h;
}
__attribute__((noinline)) static u64 pointers(const int *p, const int *end)
{
    u64 h = 1;
    for (; p != end; ++p)
        h = h * 31 + (unsigned)*p;
    return h;
}
__attribute__((noinline)) static u64 pointers_below(const int *p, const int *end)
{
    u64 h = 1;
    for (; p < end; p += 2)
        h = h * 31 + (unsigned)*p;
    return h;
}
__attribute__((noinline)) static int found(const int *p, int n, int key)
{
    int at = 0;
    while (at < n && p[at] != key)
        at++;
    return at;
}

// the same sum, one round at a time
struct Slow {
    u64 h = 1;
    volatile int rounds = 0;
    void add(u64 v)
    {
        h = h * 31 + v;
        rounds = rounds + 1;
    }
};

int main()
{
    constexpr int least = -2147483647 - 1, most = 2147483647;
    static int numbers[64];
    int wrong = 0;

    for (int i = 0; i < 64; i++)
        numbers[i] = i * 1000003;
    for (int n = 0; n <= 40; n++) {
        const int starts1[] = {0, 5, -7, least, most - 40};
        for (int from : starts1) {
            Slow s;
            for (int k = 0; k < n; k++)
                s.add((unsigned)(from + k));
            wrong += up(from, from + n) != s.h;
        }
        wrong += up(5, 5 - n) != 1;
        wrong += up(least + 5, least) != 1 || up(most, least) != 1;
        const long long starts2[] = {0, -9, -9223372036854775807ll - 1};
        for (long long from : starts2) {
            Slow s;
            for (int k = 0; k <= n; k += 3)
                s.add((u64)(from + k));
            wrong += up_to(from, from + n) != s.h;
        }
        const int starts3[] = {0, 100, most, least + 40};
        for (int from : starts3) {
            Slow s;
            for (int k = 0; k < n; k += 2)
                s.add((unsigned)(from - k));
            wrong += down(from, from - n) != s.h;
        }
        const unsigned starts4[] = {400u, 4294967295u};
        for (unsigned from : starts4) {
            Slow s;
            for (unsigned k = 0; k <= (unsigned)n; k += 5)
                s.add(from - k);
            wrong += above(from, from - (unsigned)n) != s.h;
        }
        Slow s, r, p, q;
        for (unsigned k = 9; k < 9 + (unsigned)n; k += 7)
            s.add(k);
        wrong += below(9, 9 + (unsigned)n) != s.h;
        for (int k = 0; k < n; k++) {
            r.add(4294967290u + 3u * (unsigned)k);
            p.add((unsigned)numbers[k]);
            if (!(k & 1))
                q.add((unsigned)numbers[k]);
        }
        // (as unsigned: h * 31 + i where i went round)
        Slow u;
        for (int k = 0; k < n; k++)
            u.add((unsigned)(4294967290u + (unsigned)k));
        wrong += unlike(4294967290u, 4294967290u + (unsigned)n) != u.h;
        wrong += around(4294967290u, (unsigned)n) != r.h;
        wrong += pointers(numbers, numbers + n) != p.h;
        wrong += pointers_below(numbers, numbers + n) != q.h;
        wrong += found(numbers, 64, numbers[n]) != n || found(numbers, n, -1) != n;
    }
    printf("%d\n", wrong);
    return 0;
}
