/* abi-cxx-x86_64: also built and run for x86-64 Linux (vcc-abi.py) */
#include <stdio.h>

#include "shared.h"

static void result(const char *what, int value)
{
    printf("%s = %d\n", what, value);
}

int caller_takes(Small s)
{
    event("in caller_takes", s.id);
    return s.id;
}

Small caller_makes(int id)
{
    return Small(id);
}

Pair caller_takes_pair(Pair p)
{
    return p;
}

/* within the full-expression, after the call: a parameter the function
   called destroys is gone, one the caller destroys is not yet */
#define CALL(what, expression)                                                 \
    result(what, ((expression) + (event("after " what, 0), 0)))

int main()
{
    CALL("small", take_small(Small(1)));
    CALL("two params", take_two_params(Small(2), 3, Small(4)));
    CALL("pair", take_pair(Pair(5)));
    CALL("large", take_large(Large(6)));
    CALL("holder", take_holder(Holder{Small(7)}));
    CALL("derived", take_derived(Derived(8)));
    CALL("two", take_two(Two{{Small(9), Small(10)}}));
    CALL("own", take_own(Own{Small(11)}));
    CALL("virtual", take_virtual(Virtual(12)));
    CALL("holds plain", take_holds_plain(HoldsPlain{Plain(13)}));
    CALL("asks plain", take_asks_plain(1, AsksPlain{Plain(21)}, 2));
    CALL("holds asks plain",
         take_holds_asks_plain(HoldsAsksPlain{AsksPlain{Plain(22)}}));
    CALL("box int", take_box_int(Box<int>(14)));
    CALL("box plain", take_box_plain(Box<Plain>(15)));
    int sixteen = 16;
    CALL("owner", take_owner(Owner(&sixteen)));
    CALL("move only", take_move_only(MoveOnly(17)));
    CALL("user move", take_user_move(UserMove(18)));
    CALL("early", take_early(Small(19), true));
    CALL("late", take_early(Small(20), false));
    CALL("many", take_many(1, 2, 3, 4, 5, Small(6), Pair(7), 8, Small(9)));
    {
        Small lvalue(30);
        CALL("copy", take_small(lvalue));
        CALL("move", take_small(static_cast<Small &&>(lvalue)));
        MoveOnly m = make_move_only(31);
        CALL("moved move only", take_move_only(static_cast<MoveOnly &&>(m)));
    }
    {
        Small a = make_small(40);
        Pair b = make_pair(41);
        Large c = make_large(42);
        Holder d = make_holder(43);
        int fortyfour = 44;
        Owner e = make_owner(&fortyfour);
        result("made", a.id + b.id + c.id + d.s.id + *e.p);
        CALL("temporary result", make_small(45).id);
        make_small(46);
        event("discarded", 46);
        CALL("result as argument", take_small(make_small(47)));
        CALL("pass through", pass_through(Small(48)).id);
        CALL("named", named(49).id);
    }
    {
        Sink sink(Small(60));
        event("constructed", sink.kept);
        CALL("member", sink.member(Small(61), Pair(62)));
        CALL("virtual call", sink.dynamic(Small(63)));
        int (Sink::*pm)(Small, Pair) = &Sink::member;
        CALL("member pointer", (sink.*pm)(Small(64), Pair(65)));
        CALL("function pointer", taker()(Small(66)));
        alignas(Sink) unsigned char storage[sizeof(Sink)];
        Sink *placed = new (storage) Sink(Small(67));
        event("placed", placed->kept);
    }
    result("calls back", calls_back());
    return 0;
}
