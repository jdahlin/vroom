#include "shared.h"

Bits bits_make(unsigned short v)
{
    Bits b;
    b.bits = v;
    return b;
}

unsigned short bits_get(Bits b)
{
    return b.bits;
}

Halves halves_swap(Halves h)
{
    return {h.b, h.a};
}

Mixed mixed_make(float h, short s)
{
    return {static_cast<_Float16>(h), s};
}

float mixed_sum(Mixed m)
{
    return static_cast<float>(m.h) + m.s;
}
