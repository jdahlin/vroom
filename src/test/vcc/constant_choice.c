/* A choice of two constants made of the comparison (if-conversion's truth and constants rules, the simplifier's compare
   of one): every pair of small ones, in every width, compared again; and the blocks around branches whose guess is
   wrong, which the layout moves (vir/branch-prediction.cpp). */
#include <stdio.h>

#define NOINLINE __attribute__((noinline))

#define CHOICES(X)                                                             \
    X(0, 1) X(1, 0) X(4, 5) X(5, 4) X(0, 64) X(64, 0) X(-1, 0) X(0, -1)        \
    X(-2, -1) X(0, -2147483647 - 1) X(2147483647, 2147483646) X(3, 5) X(0, 6)

#define FUNCTIONS(type, name, yes, no)                                         \
    if (which++ == at)                                                         \
        sum = sum * 31 + (long)(type)(a < b ? (yes) : (no)) +                     \
              ((type)(b ? (yes) : (no)) > (type)2) * 7 +                           \
              ((type)(a == b ? (no) : (yes)) == (type)(yes));
#define ONE(yes, no)                                                           \
    FUNCTIONS(char, c, yes, no)                                                \
    FUNCTIONS(unsigned char, u, yes, no)                                       \
    FUNCTIONS(short, s, yes, no)                                               \
    FUNCTIONS(int, i, yes, no)                                                 \
    FUNCTIONS(unsigned, n, yes, no)                                            \
    FUNCTIONS(long, l, yes, no)

NOINLINE unsigned long choose(int at, int a, int b)
{
    unsigned long sum = 1;
    int which = 0;
    CHOICES(ONE)
    return sum;
}

NOINLINE int order(int a, int b) { return a < b ? -1 : a > b ? 1 : 0; }

int errors;
NOINLINE void fail(int n) { errors += n; }

/* the null pointer and the negative number are the usual case for main */
NOINLINE int guarded(const int *p, int n)
{
    int sum = 0;

    if (!p) {
        fail(1);
        return -1;
    }
    for (int i = 0; i < n; i++) {
        if (p[i] < 0) {
            fail(p[i]);
            sum--;
        } else if (p[i] == 7) {
            fail(100);
            return -1;
        } else {
            sum += p[i];
        }
    }
    return sum;
}

int main(void)
{
    static const int values[] = {-2, -1, 0, 1, 2, 7};
    unsigned long hash = 0;

    for (int at = 0; at < 78; at++)
        for (int a = 0; a < 6; a++)
            for (int b = 0; b < 6; b++)
                hash = hash * 33 + choose(at, values[a], values[b]);
    printf("%lx\n", hash);
    for (int a = 0; a < 6; a++)
        printf("%d%d ", order(values[a], 0), order(1, values[a]));
    printf("\n%d ", guarded(0, 1));
    printf("%d ", guarded(values, 5));
    printf("%d ", guarded(values, 6));
    printf("%d\n", errors);
    return 0;
}
