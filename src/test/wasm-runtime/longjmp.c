/* setjmp and longjmp through 500 frames, twice; then exit() below main, whose status is the program's */
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>

static jmp_buf target;

__attribute__((noinline)) static int descend(int depth, volatile int *seen)
{
    volatile int here = depth;
    if (depth == 0)
        longjmp(target, 7);
    *seen = here;
    return descend(depth - 1, seen) + here;
}

int main(void)
{
    volatile int seen = 0, round = 0;
    int value = setjmp(target);
    printf("round %d value %d seen %d\n", round, value, seen);
    if (round++ < 2)
        descend(500, &seen);
    fflush(stdout);
    exit(5);
}
