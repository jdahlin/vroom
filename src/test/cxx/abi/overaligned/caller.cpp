#include "shared.h"

template <class T> static int check()
{
    T s{};
    long *p = reinterpret_cast<long *>(&s);
    p[0] = 2;
    p[1] = 3;
    if (in_registers(1, s, 4) != 1234)
        return 1;
    return on_stack(0, 0, 0, 0, 0, 0, 0, 0, 5, s, 6) != 5236;
}

int main()
{
    int failed = 0, bit = 0;
#define CHECK(T) failed |= check<T>() << bit++;
    SHAPES(CHECK)
    return failed;
}
