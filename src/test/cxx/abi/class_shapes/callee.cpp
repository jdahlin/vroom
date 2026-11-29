#include "shared.h"

long take_move(Move_only a, Deleted_all_but_move_nontrivial b, long c)
{
    return a.value + 10 * b.value + 100 * c;
}

Move_only make_move(long v)
{
    return Move_only(v);
}

float take_derived(Derived d, Mixed_union m, Floats f)
{
    return d.a + 10 * d.b + 100 * d.c + 1000 * m.f + 10000 * f.a + f.b + f.c;
}

Derived make_derived(int a)
{
    Derived d;
    d.a = a;
    d.b = a + 1;
    d.c = a + 2;
    return d;
}

Floats make_floats(float a)
{
    return {a, a + 1, a + 2};
}

long take_members(Method m, int Derived::*d, With_pointer_to_member w,
                  const Derived &object, long tail)
{
    Methods methods;
    return (methods.*m)() + 10 * (object.*d) + 100 * (object.*(w.data)) +
           1000 * tail;
}

Method make_method()
{
    return &Methods::get;
}

long take_odd(Aligned a, Packed p, Tail t, Wrapped_bool w, long z)
{
    return a.a + 10 * p.a + 100 * p.b + 1000 * t.a + 10000 * t.b +
           100000 * w.a + 1000000 * w.b + 10000000 * z;
}

Tail make_tail(long a)
{
    Tail t;
    t.a = a;
    t.b = static_cast<int>(a) + 1;
    return t;
}

long take_wide(long a, Int128_holder b, long c, Long_double_holder d, long e)
{
    return a + 10 * static_cast<long>(b.v) + 100 * c +
           1000 * static_cast<long>(d.v) + 10000 * e;
}

Int128_holder make_int128(long v)
{
    return {v};
}

Long_double_holder make_long_double(long v)
{
    return {static_cast<long double>(v)};
}
