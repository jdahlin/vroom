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

Three three_rotate(Three t)
{
    return {{t.v[1], t.v[2], t.v[0]}};
}

float three_sum(Three t)
{
    return static_cast<float>(t.v[0]) + static_cast<float>(t.v[1]) * 10 +
           static_cast<float>(t.v[2]) * 100;
}

Maybe maybe_make(long a, long b)
{
    Maybe m;
    m.value = Vector{a, b};
    m.engaged = true;
    return m;
}

long maybe_get(Maybe m)
{
    if (!m.engaged)
        return -1;
    return m.value[1];
}
