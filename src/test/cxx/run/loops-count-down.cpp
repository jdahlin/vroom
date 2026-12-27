/* Loops whose counter only their test reads run as often as before when it counts down: from and
   to any number, with steps that miss the bound, through zero and over the end of the type; and a
   value that one way of a branch reads is the same when it is made there. */
extern "C" int printf(const char *, ...);
#define N __attribute__((noinline))
static unsigned long long rounds;
N void work() { rounds++; }
N unsigned long long ran()
{
    unsigned long long r = rounds;
    rounds = 0;
    return r;
}
N void up(int from, int to) { for (int i = from; i < to; i++) work(); }
N void down(int from, int to) { for (int i = from; i > to; i--) work(); }
N void up_wide(long long from, long long to) { for (long long i = from; i < to; i++) work(); }
N void up_unsigned(unsigned from, unsigned to) { for (unsigned i = from; i < to; i++) work(); }
N void until(unsigned from, unsigned to) { for (unsigned i = from; i != to; i++) work(); }
N void until_byte(unsigned char from, unsigned char to) { for (unsigned char i = from; i != to; i++) work(); }
N void once_or_more(int n) { int i = 0; do work(); while (++i < n); }
N void at_most(int n) { for (int i = 0; i <= n; i++) work(); }
N void in_threes(int n) { for (int i = 0; i < n; i += 3) work(); }
N void constant() { for (int i = -7; i < 12; i += 5) work(); }
N void constant_down() { for (int i = 20; i > 3; i -= 4) work(); }
N void half_full(int n) { if (n > 4) for (int i = 4; i < n; i++) work(); }
N int found(const int *p, int n, int x)
{
    /* (another way out) */
    for (int i = 0; i < n; i++, p++) {
        work();
        if (*p == x)
            return 1;
    }
    return 0;
}
N void nested(int n, int m)
{
    for (int i = 0; i < n; i++)
        for (int j = 0; j < m; j++)
            work();
}
N int skipped(const int *p, int n)
{
    int sum = 0;
    for (int i = 0; i < n; i++, p++) {
        if (*p & 1)
            continue;
        work();
        sum += *p;
    }
    return sum;
}
N long long one_way(int a, int b, bool which)
{
    long long wide = a, product = wide * b, other = product ^ a;
    if (which)
        return product + other;
    work();
    return b;
}
N long long behind(int a, int n)
{
    long long last = 0;
    for (int i = 0; i < n; i++) {
        work();
        a = a * 3 + 1;
        last = (long long)a * 7;
    }
    return last;
}
int main()
{
    const int bounds[] = {-2147483647 - 1, -3, -1, 0, 1, 2, 7};
    for (int from : bounds)
        for (int to : bounds) {
            if ((long long)to - from < 100) up(from, to);
            printf("%llu ", ran());
            if ((long long)from - to < 100) down(from, to);
            printf("%llu ", ran());
            if ((long long)to - from < 100) up_wide(from, to);
            printf("%llu ", ran());
            if ((unsigned)to - (unsigned)from < 100 || (unsigned)from > (unsigned)to) up_unsigned(from, to);
            printf("%llu ", ran());
            if ((unsigned)to - (unsigned)from < 100) until(from, to);
            printf("%llu ", ran());
            until_byte(from, to);
            printf("%llu\n", ran());
        }
    for (int n = -1; n < 8; n++) {
        once_or_more(n);
        printf("%llu ", ran());
        at_most(n);
        printf("%llu ", ran());
        in_threes(n);
        printf("%llu ", ran());
        half_full(n);
        printf("%llu ", ran());
        nested(n, 3);
        printf("%llu ", ran());
        const int p[] = {4, 9, 2, 6, 3, 8, 1, 5};
        int f = found(p, n, 6);
        printf("%d %llu ", f, ran());
        int s = skipped(p, n);
        printf("%d %llu ", s, ran());
        long long w = one_way(n * 1000003, -77777, n & 1);
        printf("%lld %llu ", w, ran());
        w = behind(n, n);
        printf("%lld %llu\n", w, ran());
    }
    constant();
    printf("%llu ", ran());
    constant_down();
    printf("%llu\n", ran());
}
