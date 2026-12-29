/* The headers of a freestanding C implementation, beside libc's. */
#include <float.h>
#include <iso646.h>
#include <limits.h>
#include <stdalign.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdnoreturn.h>
#include <string.h>

static int sum(int count, ...)
{
    va_list list;
    int total = 0;
    va_start(list, count);
    while (count--)
        total += va_arg(list, int);
    va_end(list);
    return total;
}

struct pair {
    char first;
    alignas(16) int second;
};

int main(void)
{
    atomic_int counter = 0;
    atomic_fetch_add(&counter, 3);
    bool right = sum(3, 1, 2, 3) == 6 and offsetof(struct pair, second) == 16;
    right = right && counter == 3 && UINT64_MAX == ULLONG_MAX && DBL_DIG == 15;
    return right ? EXIT_SUCCESS : EXIT_FAILURE;
}
