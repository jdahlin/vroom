/* zlib's slide_hash inlined into a caller, and other `do` loops of one block: each length from 1 past two vectors,
 * at each alignment, against the same done one element at a time.  Nothing outside the array may change. */
#include <stdio.h>

typedef unsigned short Pos;
struct state {
    unsigned w_size, hash_size;
    Pos *prev, *head;
    int slid;
};

static void slide_hash(struct state *s)
{
    unsigned n, m;
    Pos *p;
    unsigned wsize = s->w_size;

    n = s->hash_size;
    p = &s->head[n];
    do {
        m = *--p;
        *p = (Pos)(m >= wsize ? m - wsize : 0);
    } while (--n);
    n = wsize;
    p = &s->prev[n];
    do {
        m = *--p;
        *p = (Pos)(m >= wsize ? m - wsize : 0);
    } while (--n);
    s->slid = 1;
}
__attribute__((noinline)) void fill_window(struct state *s, unsigned more)
{
    if (more > s->w_size)
        slide_hash(s);
}

static void add_up(int *a, const int *b, unsigned n)
{
    do {
        *a++ += *b++;
    } while (--n);
}
__attribute__((noinline)) void add_twice(int *a, const int *b, unsigned n)
{
    add_up(a, b, n);
    add_up(a, b, n);
}

static unsigned sum(const unsigned *a, unsigned n)
{
    unsigned total = 0;

    do {
        total += *a++;
    } while (--n);
    return total;
}
__attribute__((noinline)) unsigned sum_both(const unsigned *a, const unsigned *b, unsigned n)
{
    return sum(a, n) + 3 * sum(b, n);
}

static Pos head[80], prev[80];
static int to[80], from[80];
static unsigned left[80], right[80];
static volatile unsigned step = 7919;

static Pos start(unsigned i)
{
    return (Pos)(i * step + (i % 5 ? 0 : 65530));
}

static unsigned slid(unsigned v, unsigned wsize)
{
    return v >= wsize ? v - wsize : 0;
}

int main(void)
{
    unsigned bad = 0;

    for (unsigned at = 0; at < 8; at++)
        for (unsigned n = 1; n <= 40; n++) {
            unsigned other = 41 - n, expected = 0;
            struct state s = {n, other, prev + 8 + at, head + 8 + at, 0};

            for (unsigned i = 0; i < 80; i++) {
                head[i] = start(i), prev[i] = start(i + 100);
                to[i] = (int)i * 3, from[i] = (int)(i * step);
                left[i] = i * step * step, right[i] = ~i;
            }
            fill_window(&s, n + 1);
            add_twice(to + 8 + at, from + 8, n);
            bad += s.slid != 1;
            for (unsigned i = 0; i < 80; i++) {
                unsigned k = i - 8 - at;

                bad += head[i] != (k < other ? slid(start(i), n) : start(i));
                bad += prev[i] != (k < n ? slid(start(i + 100), n) : start(i + 100));
                bad += to[i] != (int)i * 3 + (k < n ? 2 * (int)((k + 8) * step) : 0);
            }
            for (unsigned i = 0; i < n; i++)
                expected += left[at + i] + 3 * right[i];
            bad += sum_both(left + at, right, n) != expected;
        }
    /* a window of more than 16 bits: every entry is below it */
    static Pos large[70000];
    struct state s = {70000, 9, large, head, 0};

    large[3] = 65535, head[4] = 65535;
    fill_window(&s, 70001);
    bad += large[3] != 0 || head[4] != 0;
    printf("%u\n", bad);
    return bad != 0;
}
