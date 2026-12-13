/* vtest: ok 0 */
#include <stdio.h>
#include <stdlib.h>

/* vlink sorts .init_array.N by N, as lld: 101, 102, then the unprioritized one */
static int step;

static void third(void) __attribute__((constructor));
static void second(void) __attribute__((constructor(102)));
static void first(void) __attribute__((constructor(101)));

static void first(void) { if (step++ != 0) abort(); }
static void second(void) { if (step++ != 1) abort(); }
static void third(void) { if (step++ != 2) abort(); }

int main(void)
{
    return step == 3 ? 0 : 1;
}
