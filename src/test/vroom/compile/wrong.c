/* wrong.c: a warning in a header's macro, and errors with places. */
#include "wrong.h"
int first(void)
{
    return missing;
}
int second(void)
{
    unsigned x = 1
    return x;
}
