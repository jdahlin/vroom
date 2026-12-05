/* abi-cxx-x86_64: also built and run for x86-64 Linux (vcc-abi.py) */
#include <stdio.h>

#include "shared.h"

static void result(const char *what, int value)
{
    printf("%s = %d\n", what, value);
}

int through_virtual(Consumer &c)
{
    int x = 0;
    return c.occurrence(&x, 3, Ref<int>{&x, 1}, 40, Info{});
}

int main()
{
    long l = 0;
    short s = 0;
    result("unnamed parameter", unnamed_parameter(Ref<long>{&l, 1}, 11));
    result("named, unused", named_unused(Ref<short>{&s, 2}, 22));
    result("virtual", through_virtual(make_consumer()));
    return 0;
}
