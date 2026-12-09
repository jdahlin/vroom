#include "shared.h"

Tail tail_next(Tail t)
{
    t.l = t.l + t.l;
    t.k += 1;
    t.j += 2;
    t.i += 3;
    return t;
}

Head head_next(Head h)
{
    h.l = h.l + h.l;
    h.k += 1;
    h.j += 2;
    h.i += 3;
    return h;
}
