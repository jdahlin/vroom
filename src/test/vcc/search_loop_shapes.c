/* search-loops (vir/pass/search-loops.cpp): the shapes of loop it takes, each against a loop
   it does not (a volatile index), from every alignment, with the match at every index and
   with none: int and unsigned indices, a pointer that walks to an end or to a sentinel, a
   return from the loop, 16-bit elements (also with a key no element can hold), conditions
   other than equality, and a record's field, which it leaves alone. */
#include <stdio.h>

#define NOINLINE __attribute__((noinline))

NOINLINE static long ref(const int *a, long n, int k)
{
    volatile long i;

    for (i = 0; i < n; i++)
        if (a[i] == k)
            break;
    return i;
}

NOINLINE static int f_int(const int *a, int n, int k)
{
    int i;

    for (i = 0; i < n; i++)
        if (a[i] == k)
            break;
    return i;
}

NOINLINE static unsigned f_unsigned(const unsigned *a, unsigned n, unsigned k)
{
    unsigned i;

    for (i = 0; i < n; i++)
        if (a[i] == k)
            break;
    return i;
}

NOINLINE static unsigned long f_size(const int *a, unsigned long n, int k)
{
    unsigned long i;

    for (i = 0; i != n; i++)
        if (a[i] == k)
            break;
    return i;
}

NOINLINE static const int *f_pointer(const int *p, const int *e, int k)
{
    for (; p != e; ++p)
        if (*p == k)
            break;
    return p;
}

NOINLINE static const int *f_pointer_less(const int *p, const int *e, int k)
{
    for (; p < e; ++p)
        if (*p == k)
            return p;
    return 0;
}

NOINLINE static int f_return(const int *a, int n, int k)
{
    for (int i = 0; i < n; i++)
        if (k == a[i])
            return i;
    return -1;
}

NOINLINE static const int *f_sentinel(const int *p, int k)
{
    while (*p != k)
        p++;
    return p;
}

NOINLINE static long f_sentinel_index(const int *a, int k)
{
    int i = 0;

    while (a[i] != k)
        i++;
    return i;
}

NOINLINE static long f_short(const short *a, long n, short k)
{
    long i;

    for (i = 0; i < n; i++)
        if (a[i] == k)
            break;
    return i;
}

NOINLINE static long f_short_wide_key(const unsigned short *a, long n, int k)
{
    long i;

    for (i = 0; i < n; i++)
        if (a[i] == k)
            break;
    return i;
}

NOINLINE static long f_not_equal(const int *a, long n, int k)
{
    long i;

    for (i = 0; i < n; i++)
        if (a[i] != k)
            break;
    return i;
}

NOINLINE static long f_greater(const int *a, long n, int k)
{
    long i;

    for (i = 0; i < n; i++)
        if (a[i] > k)
            break;
    return i;
}

NOINLINE static long f_below(const unsigned *a, long n, unsigned k)
{
    long i;

    for (i = 0; i < n; i++)
        if (k > a[i])
            break;
    return i;
}

struct Record {
    int key, value;
};

NOINLINE static long f_record(const struct Record *a, long n, int k)
{
    long i;

    for (i = 0; i < n; i++)
        if (a[i].key == k)
            break;
    return i;
}

int main(void)
{
    static int buffer[120];
    static short narrow[160];
    static struct Record records[80];
    long bad = 0;

    for (int offset = 0; offset < 9; offset++) {
        int *a = buffer + offset;

        for (long n = 0; n <= 75; n++) {
            for (long j = 0; j < n; j++)
                a[j] = (int)(j * 7 + 3);
            a[n] = -9; /* the sentinel */
            for (long j = 0; j <= n; j++) {
                int k = -1;

                if (j < n)
                    k = a[j];
                long want = ref(a, n, k);

                bad += f_int(a, (int)n, k) != want;
                bad += f_unsigned((const unsigned *)a, (unsigned)n,
                                  (unsigned)k) != want;
                bad += f_size(a, (unsigned long)n, k) != (unsigned long)want;
                bad += f_pointer(a, a + n, k) != a + want;
                if (want < n) {
                    bad += f_pointer_less(a, a + n, k) != a + want;
                    bad += f_return(a, (int)n, k) != want;
                    bad += f_sentinel(a, k) != a + want;
                    bad += f_sentinel_index(a, k) != want;
                } else {
                    bad += f_pointer_less(a, a + n, k) != 0;
                    bad += f_return(a, (int)n, k) != -1;
                    bad += f_sentinel(a, -9) != a + n;
                    bad += f_sentinel_index(a, -9) != n;
                }
            }
            /* a run of equal elements, then others; rising values */
            for (long j = 0; j <= n; j++) {
                for (long i = 0; i < n; i++)
                    a[i] = 5 + (i >= j);
                bad += f_not_equal(a, n, 5) != j;
                for (long i = 0; i < n; i++)
                    a[i] = (int)(i * 3 - 40);
                long limit = j * 3 - 41;

                bad += f_greater(a, n, (int)limit) != j;
                for (long i = 0; i < n; i++)
                    a[i] = (int)(0x80000000u - 40 + (unsigned)(n - i) * 3);
                bad += f_below((const unsigned *)a, n,
                               0x80000000u - 40 + (unsigned)(n - j) * 3 + 1) !=
                       j;
            }
        }
    }
    for (int offset = 0; offset < 17; offset++) {
        short *a = narrow + offset;

        for (long n = 0; n <= 100; n++) {
            for (long j = 0; j < n; j++)
                a[j] = (short)(j * 601 - 30000);
            for (long j = 0; j < n; j++) {
                bad += f_short(a, n, a[j]) != j;
                bad += f_short_wide_key((const unsigned short *)a, n,
                                        (unsigned short)a[j]) != j;
                /* equal in the low 16 bits only: no element is the key */
                bad += f_short_wide_key((const unsigned short *)a, n,
                                        (unsigned short)a[j] + 0x10000) != n;
            }
            bad += f_short(a, n, 30001) != n;
        }
    }
    for (long j = 0; j < 80; j++)
        records[j].key = (int)j;
    for (long j = 0; j < 80; j++)
        bad += f_record(records, 80, (int)j) != j;
    printf("%ld\n", bad);
    return bad != 0;
}
