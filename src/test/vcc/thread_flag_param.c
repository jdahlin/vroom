/* Jump threading of a constant block parameter through xor/icmp into a loop
   header that has parameters of its own (condition-merge.cpp): the threaded
   edges must pass the header the values they had through the join. */
#include <stdio.h>

static int seq[] = {89, 90, 3, 91, 10, 89, 7, 0};
static int pos;
__attribute__((noinline)) static int next_raw(void) { return seq[pos++]; }

static int skip_ws(int *count)
{
    int t, n = 0;
    do {
        t = next_raw();
        n++;
    } while (!(t == 89 || t == 90 || t == 91));
    *count += n;
    return t;
}

__attribute__((noinline)) static int classify(int k, int acc)
{
    int hit;
    for (;;) {
        hit = k == 3 || k == 10;
        if ((hit ^ 1) == 0)
            return acc + k;
        if (hit != 0)
            return -1;
        acc += 2;
        k--;
        if (k < 0)
            return acc;
    }
}

int main(void)
{
    int c = 0, a = skip_ws(&c), b = skip_ws(&c), d = skip_ws(&c);
    printf("%d %d %d %d\n", a, b, d, c);
    printf("%d %d %d\n", classify(5, 1), classify(10, 0), classify(1, 4));
    return 0;
}
