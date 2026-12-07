/* Increments behind their base's last use (-fsink-increments, at -O2; vir/pass/increment-sink.cpp):
   a sum that moves must not stand past a reader of itself, and a pointer's old value stays
   valid until its last use.  Each function below is one that a wrong sink breaks. */
#include <stdio.h>
#include <string.h>

/* zlib's inflate_fast copy loop: three post-increments a round, a tail after the loop */
__attribute__((noinline)) static void copy(unsigned char *out, const unsigned char *from, unsigned len)
{
    do {
        *out++ = *from++;
        *out++ = *from++;
        *out++ = *from++;
        len -= 3;
    } while (len > 2);
    if (len) {
        *out++ = *from++;
        if (len > 1)
            *out++ = *from++;
    }
}

/* the sum is read before the old value's last use */
__attribute__((noinline)) static int read_new_then_old(const unsigned char *p)
{
    const unsigned char *q = p + 3;
    int a = *q;
    int b = p[0] + p[1];
    return a * 100 + b + (int)(q - p);
}

/* zlib's longest_match: `*++scan == *++match` chains compared from memory */
__attribute__((noinline)) static int match_length(const unsigned char *scan, const unsigned char *match, const unsigned char *end)
{
    const unsigned char *start = scan;
    do {
    } while (*++scan == *++match && scan < end);
    return (int)(scan - start);
}

/* two increments of one base, one of them read between uses of the base */
__attribute__((noinline)) static int two_sums(int *p, int n)
{
    int sum = 0;
    for (int i = 0; i < n; i++) {
        int *a = p + 1;
        int *b = p + 2;
        sum += p[0] + *b;
        sum += *a;
        p = b;
    }
    return sum;
}

/* a subtraction of a constant, and an integer counter */
__attribute__((noinline)) static int counters(const char *s, int n)
{
    int k = n - 1, sum = 0;
    while (n > 0) {
        sum += s[n - 1] + k;
        n -= 1;
        k = n - 1;
    }
    return sum + k;
}

/* the sum is the loop's carried value and is stored */
__attribute__((noinline)) static long carried(long *out, const long *in, int n)
{
    long *o = out;
    const long *i = in;
    long total = 0;
    while (n--) {
        long v = *i;
        total += v;
        *o = total;
        o += 1;
        i += 1;
    }
    return (o - out) * 1000 + (i - in) + total;
}

/* the old pointer is compared after the sum was made */
__attribute__((noinline)) static int compare_old(const unsigned char *p, const unsigned char *q)
{
    const unsigned char *p1 = p + 1;
    const unsigned char *q1 = q + 1;
    int eq = *p == *q;
    return eq * 10 + (*p1 == *q1) + (int)(q1 - p1);
}

int main(void)
{
    unsigned char src[16], dst[16];
    int ints[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    long in[5] = {10, 20, 30, 40, 50}, out[5] = {0};
    char text[] = "abcdef";

    for (int i = 0; i < 16; i++)
        src[i] = (unsigned char)(i * 7 + 1);
    for (unsigned len = 3; len < 14; len++) {
        memset(dst, 0, sizeof dst);
        copy(dst, src, len);
        printf("copy %u:", len);
        for (int i = 0; i < 16; i++)
            printf(" %d", dst[i]);
        printf("\n");
    }
    printf("read_new_then_old %d\n", read_new_then_old(src));
    {
        unsigned char a[8] = {1, 2, 3, 4, 5, 6, 7, 8}, b[8] = {1, 2, 3, 4, 9, 6, 7, 8};
        printf("match_length %d %d\n", match_length(a, b, a + 7), match_length(a, a, a + 5));
    }
    printf("two_sums %d\n", two_sums(ints, 3));
    printf("counters %d\n", counters(text, 6));
    printf("carried %ld", carried(out, in, 5));
    for (int i = 0; i < 5; i++)
        printf(" %ld", out[i]);
    printf("\n");
    printf("compare_old %d %d\n", compare_old(src, src), compare_old(src, src + 2));
    return 0;
}
