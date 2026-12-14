/* abi-cxx-x86_64: also built and run for x86-64 Linux (vcc-abi.py) */
#include <stdio.h>

#include "shared.h"

void callee_takes_empty(Matcher, int x)
{
    printf("called back %d\n", x);
}

int main()
{
    int count = 0;
    takes_empty(&count, 1, Matcher(), &count, Empty(), 2, Pair_of_empty(), 3);
    printf("%ld\n", takes_stack(1, 2, 3, 4, 5, 6, Empty(), 7, Matcher(), 8));
    With_empty_base based;
    based.value = 3;
    printf("%g\n", takes_mixed({Empty(), 1.5f}, {2.5, Empty()}, based,
                               {4.5, Empty()}, 5.5));
    printf("%ld\n", takes_many(10, Many_empty(), 20));
    long seven = 7;
    printf("%ld %ld\n", takes_leading({Empty(), &seven}, 5),
           *makes_leading(&seven).value);
    makes_empty(&count);
    printf("%d %g\n", count, makes_double(6.5).value);
    calls_back();
}
