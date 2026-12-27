/* longjmp called through a pointer, as libpng does for its callers. */
#include <setjmp.h>
#include <stdio.h>

typedef void (*jump)(jmp_buf, int);
static jump kept = longjmp;
static jmp_buf place;

__attribute__((noinline)) static void leave(jump by, int value)
{
    by(place, value);
}

int main(void)
{
    int value = setjmp(place);

    if (value == 0)
        leave(kept, 3);
    if (value == 3)
        leave(longjmp, 4);
    printf("%d\n", value);
    return 0;
}
