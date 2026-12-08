#include "shared.h"

template <class T> static long digits(long i, T &s, long j)
{
    long *p = reinterpret_cast<long *>(&s);
    return i * 1000 + p[0] * 100 + p[1] * 10 + j;
}

#define DEFINE(T) \
    long in_registers(int i, T s, int j) \
    { \
        return digits(i, s, j); \
    } \
    long on_stack(long, long, long, long, long, long, long, long, long i, T s, \
                  long j) \
    { \
        return digits(i, s, j); \
    }
SHAPES(DEFINE)
