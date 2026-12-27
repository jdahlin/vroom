/* loops that fill or copy memory, which -O1 and up make calls of memset and memcpy: the same
   bytes, and none beside them, for every count, direction, width and test of the bound */
#include <string.h>

#define N 40
#define NOINLINE __attribute__((noinline))

NOINLINE void up(int *p, long n) { for (long i = 0; i < n; i++) p[i] = 0; }
NOINLINE void up_unsigned(int *p, unsigned n) { for (unsigned i = 0; i < n; i++) p[i] = -1; }
NOINLINE void through(short *p, short *e) { for (; p != e; p++) *p = 0x0101; }
NOINLINE void down(int *p, long n) { for (long i = n - 1; i >= 0; i--) p[i] = 0; }
NOINLINE void byte(char *p, int n, int c) { for (int i = 0; i < n; i++) p[i] = c; }
NOINLINE void inclusive(char *p, int from, int to) { for (int i = from; i <= to; i++) p[i] = 1; }
NOINLINE void by_bytes(char *p, long n) { for (long i = 0; i < n; i += 4) *(int *)(p + i) = 0; }
NOINLINE void by_bytes_signed(char *p, int n) { for (int i = 0; i < n; i += 4) *(int *)(p + i) = 0; }
/* no fill: another value than one byte's, a gap, an index that wraps, one element after another */
NOINLINE void seven(int *p, long n) { for (long i = 0; i < n; i++) p[i] = 7; }
NOINLINE void gap(char *p, long n) { for (long i = 0; i < n; i++) p[2 * i] = 0; }
NOINLINE void wraps(char *p, unsigned char from, int n) { for (int i = 0; i < n; i++) p[from++] = 0; }
NOINLINE void smear(char *p, long n) { for (long i = 0; i < n; i++) p[i + 1] = p[i]; }
NOINLINE long sum_then_clear(int *p, long n)
{
    long s = 0;
    for (long i = 0; i < n; i++) {
        s += p[i];
        p[i] = 0;
    }
    return s;
}
/* the counter goes on to be read behind the loop */
NOINLINE long count(int *p, long n) { long i = 0; for (; i < n; i++) p[i] = 0; return i; }
NOINLINE int copied(const int *p, int n, int at)
{
    int t[N];
    for (int i = 0; i < n; i++)
        t[i] = p[i];
    return at < n ? t[at] : -1;
}
NOINLINE int reversed(const int *p, int n, int at)
{
    int t[N];
    for (int i = n - 1; i >= 0; i--)
        t[i] = p[i];
    return at < n ? t[at] : -1;
}
/* a copy whose source the loop writes too */
NOINLINE int copied_and_cleared(int *p, int n, int at)
{
    int t[N];
    for (int i = 0; i < n; i++) {
        t[i] = p[i];
        p[i] = 0;
    }
    return at < n ? t[at] : -1;
}
NOINLINE void rows(int n, int m[n][N]) { for (int i = 0; i < n; i++) for (int j = 0; j < n; j++) m[i][j] = 0; }

static int a[N + 2], b[N][N];
static char c[4 * N + 8];

/* a holds `value` in [1, 1 + n) and i + 1 elsewhere */
static int holds(int n, int value)
{
    for (int i = 0; i < N + 2; i++) {
        int want = i + 1;
        if (i >= 1 && i < 1 + n)
            want = value;
        if (a[i] != want)
            return 0;
    }
    return 1;
}
static void fresh(void)
{
    for (int i = 0; i < N + 2; i++)
        a[i] = i + 1;
    memset(c, 9, sizeof c);
}
/* c holds `value` in [from, to) and 9 elsewhere */
static int bytes_hold(int from, int to, int value)
{
    for (int i = 0; i < (int)sizeof c; i++)
        if (c[i] != (i >= from && i < to ? value : 9))
            return 0;
    return 1;
}

/* the store in front of the test runs once more than the test holds */
__attribute__((noinline)) void store_first(int *p, int n)
{
    for (int i = 0;; i++) {
        p[i] = 0;
        if (i >= n)
            break;
    }
}
static int whole[N], other[N];
__attribute__((noinline)) void tested_at_end(void)
{
    int i = 1;
    do {
        whole[i] = other[i];
        i++;
    } while (i < N);
}
int main(void)
{
    for (int n = -1; n <= N; n++) {
        int m = n < 0 ? 0 : n;
        fresh(); up(a + 1, n); if (!holds(m, 0)) return 1;
        fresh(); up_unsigned(a + 1, m); if (!holds(m, -1)) return 2;
        fresh(); through((short *)c + 1, (short *)c + 1 + m); if (!bytes_hold(2, 2 + 2 * m, 1)) return 3;
        fresh(); down(a + 1, n); if (!holds(m, 0)) return 4;
        fresh(); byte(c + 3, n, 0x1234); if (!bytes_hold(3, 3 + m, 0x34)) return 5;
        fresh(); inclusive(c, 2, n); if (!bytes_hold(2, n + 1, 1)) return 6;
        fresh(); by_bytes(c + 4, n); if (!bytes_hold(4, 4 + (m + 3) / 4 * 4, 0)) return 7;
        fresh(); by_bytes_signed(c + 4, n); if (!bytes_hold(4, 4 + (m + 3) / 4 * 4, 0)) return 8;
        fresh(); seven(a + 1, n); if (!holds(m, 7)) return 9;
        fresh(); gap(c, n);
        for (int i = 0; i < 2 * N; i++)
            if (c[i] != (i % 2 || i / 2 >= m ? 9 : 0)) return 10;
        fresh(); c[0] = 5; smear(c, n);
        for (int i = 0; i <= N; i++)
            if (c[i] != (i <= m ? 5 : 9)) return 11;
        fresh(); if (sum_then_clear(a + 1, n) != m * (m + 3L) / 2 || !holds(m, 0)) return 12;
        fresh(); if (count(a + 1, n) != m || !holds(m, 0)) return 13;
        for (int at = 0; at < N; at++) {
            int want = at < n ? at + 2 : -1;
            fresh(); if (copied(a + 1, n, at) != want) return 14;
            if (reversed(a + 1, n, at) != want || !holds(0, 0)) return 15;
            if (copied_and_cleared(a + 1, n, at) != want || !holds(m, 0)) return 16;
        }
        memset(b, 1, sizeof b);
        rows(m, b);
        for (int i = 0; i < N; i++)
            for (int j = 0; j < N; j++)
                if (b[i][j] != (i < m && j < m ? 0 : 0x01010101)) return 17;
    }
    for (int n = 0; n < N - 1; n++) {
        fresh();
        store_first(a + 1, n);
        if (!holds(n + 1, 0))
            return 19;
    }
    for (int i = 0; i < N; i++)
        other[i] = i + 1;
    tested_at_end();
    for (int i = 0; i < N; i++)
        if (whole[i] != (i ? i + 1 : 0))
            return 20;
    static char ring[256];
    memset(ring, 1, sizeof ring);
    wraps(ring, 250, 12);
    for (int i = 0; i < 256; i++)
        if (ring[i] != (i >= 250 || i < 6 ? 0 : 1)) return 18;
    return 0;
}
