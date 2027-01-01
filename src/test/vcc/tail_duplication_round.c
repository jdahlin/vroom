/* The end of a short loop's round is copied to both arms of its `if` (vir/pass/tail-duplication.cpp): left by either,
   with values that the next round and what is behind the loop read. */
#include <stdio.h>

struct object {
    int count;
};

__attribute__((noinline)) static int share(struct object **to,
                                           struct object **from, int n)
{
    int kept = 0;

    for (int i = n; --i >= 0;) {
        struct object *o = from[i];
        if (o->count >= 0) {
            o->count++;
            *to++ = o;
        } else {
            *to++ = from[0];
            kept += i + 1;
        }
    }
    return kept;
}

__attribute__((noinline)) static unsigned steps(unsigned n)
{
    unsigned count = 0;

    while (n != 1) {
        if (n & 1)
            n = n * 3 + 1;
        else
            n /= 2;
        count++;
    }
    return count;
}

int main(void)
{
    struct object all[5] = {{1}, {-1}, {0}, {-7}, {2147483646}};
    struct object *from[5], *to[5] = {0};

    for (int i = 0; i < 5; i++)
        from[i] = &all[i];
    for (int n = 0; n < 6; n++) {
        printf("%d:", share(to, from, n));
        for (int i = 0; i < n; i++)
            printf(" %d", (int)(to[i] - all));
        printf("\n");
    }
    for (int i = 0; i < 5; i++)
        printf("%d ", all[i].count);
    printf("\n%u %u %u\n", steps(1), steps(27), steps(97));
    return 0;
}
