/* search-loops (vir/pass/search-loops.cpp): the first element equal to a key, from every
   alignment of the array, with the match at every index and with none; with the page after
   the match unreadable and a bound that reaches into it (the loop stops at the match, so the
   vector loads may not read past the page the match is in); and 64-bit elements, which the
   pass leaves alone. */
#include <stdio.h>
#include <string.h>

#if defined(__linux__)
extern void *mmap(void *, unsigned long, int, int, int, long);
extern int mprotect(void *, unsigned long, int);
#endif

__attribute__((noinline)) static long find32(const int *a, long n, int key)
{
    long i;

    for (i = 0; i < n; i++)
        if (a[i] == key)
            break;
    return i;
}

__attribute__((noinline)) static long find64(const long *a, long n, long key)
{
    long i;

    for (i = 0; i < n; i++)
        if (a[i] == key)
            break;
    return i;
}

__attribute__((noinline)) static long find_from(const int *a, long from, long n,
                                                int key)
{
    long i;

    for (i = from; i < n; i++)
        if (a[i] == key)
            break;
    return i;
}

int main(void)
{
    static int buffer[160];
    static long wide[96];
    long bad = 0;

    for (int offset = 0; offset < 16; offset++) {
        int *a = buffer + offset;

        for (long n = 0; n <= 70; n++) {
            for (long j = 0; j < n; j++)
                a[j] = (int)(j + 1);
            for (long j = 0; j < n; j++)
                bad += find32(a, n, (int)(j + 1)) != j;
            bad += find32(a, n, -1) != n;
            bad += find32(a, -5, 1) != 0;
            for (long from = 0; from <= n; from += 3)
                bad += find_from(a, from, n, (int)n) != (n > from ? n - 1 : from);
        }
    }
    for (int offset = 0; offset < 8; offset++) {
        long *a = wide + offset;

        for (long n = 0; n <= 40; n++) {
            for (long j = 0; j < n; j++)
                a[j] = (j + 1) << 33;
            for (long j = 0; j < n; j++)
                bad += find64(a, n, (j + 1) << 33) != j;
            bad += find64(a, n, 7) != n;
        }
    }
    /* an array that is not a multiple of its element's size from a 32-byte boundary */
    {
        char bytes[400];
        int *a = (int *)(void *)(bytes + 1);
        int v;

        for (long j = 0; j < 90; j++) {
            v = (int)(j + 100);
            memcpy(a + j, &v, sizeof v);
        }
        for (long j = 0; j < 90; j++)
            bad += find32(a, 90, (int)(j + 100)) != j;
    }
    /* the match is the last element of a page, the next page cannot be read (65536: a page
       boundary whatever the page size) */
#if defined(__linux__)
    {
        unsigned long half = 65536;
        char *map = mmap(0, 2 * half, 3, 0x22, -1, 0);

        if (map == (void *)-1)
            return 2;
        if (mprotect(map + half, half, 0))
            return 3;
        for (long back = 1; back <= 40; back++) {
            int *a = (int *)(void *)(map + half) - back;

            for (long j = 0; j < back; j++)
                a[j] = 0;
            for (long j = 0; j < back; j++) {
                a[j] = 9;
                bad += find32(a, 1000000, 9) != j;
                a[j] = 0;
            }
        }
    }
#endif
    printf("%ld\n", bad);
    return bad != 0;
}
