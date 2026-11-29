/* abi-cxx-x86_64: also built and run for x86-64 Linux (vcc-abi.py) */
#include <stdio.h>

#include "shared.h"

int main()
{
    printf("%ld\n", take_move(Move_only(1), Deleted_all_but_move_nontrivial(2),
                              3));
    printf("%ld\n", make_move(4).value);
    Derived d;
    d.a = 1;
    d.b = 2.5f;
    d.c = 3.5f;
    Mixed_union m;
    m.f = 4.5f;
    printf("%g\n", take_derived(d, m, {1, 2, 3}));
    printf("%g %g\n", make_derived(7).c, make_floats(8).c);
    With_pointer_to_member w{&Derived::a};
    printf("%ld\n", take_members(&Methods::get, &Derived::a, w, d, 9));
    Methods methods;
    printf("%d\n", (methods.*make_method())());
    Tail t;
    t.a = 5;
    t.b = 6;
    printf("%ld\n", take_odd({1}, {2, 3}, t, {true, {}, false}, 7));
    printf("%ld %d\n", make_tail(11).a, make_tail(11).b);
    printf("%ld\n", take_wide(1, {2}, 3, {4}, 5));
    printf("%ld %ld\n", static_cast<long>(make_int128(12).v),
           static_cast<long>(make_long_double(13).v));
}
