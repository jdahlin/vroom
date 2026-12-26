#include <stdio.h>

#include "shared.h"

void event(const char *what, int id)
{
    printf("%s %d\n", what, id);
}

int take_small(Small s)
{
    event("in take_small", s.id);
    return s.id;
}

int take_two_params(Small a, int between, Small b)
{
    event("in take_two_params", between);
    return a.id + b.id;
}

int take_pair(Pair p)
{
    return p.id + static_cast<int>(p.second);
}

int take_large(Large l)
{
    return l.id + static_cast<int>(l.rest[3]);
}

int take_holder(Holder h)
{
    return h.s.id;
}

int take_derived(Derived d)
{
    return d.id;
}

int take_two(Two t)
{
    return t.s[0].id + t.s[1].id;
}

int take_own(Own o)
{
    return o.s.id;
}

int take_virtual(Virtual v)
{
    return v.get();
}

int take_holds_plain(HoldsPlain h)
{
    return h.p.id;
}

int take_asks_plain(int before, AsksPlain a, int after)
{
    return before + a.p.id + static_cast<int>(a.second) + after;
}

int take_holds_asks_plain(HoldsAsksPlain h)
{
    return h.a.p.id;
}

int take_box_int(Box<int> b)
{
    return b.value;
}

int take_box_plain(Box<Plain> b)
{
    return b.value.id;
}

int take_owner(Owner o)
{
    return *o.p;
}

int take_move_only(MoveOnly m)
{
    return m.id;
}

int take_user_move(UserMove m)
{
    return m.id;
}

int take_early(Small s, bool early)
{
    Small local(500);
    if (early)
        return s.id;
    event("late", s.id);
    return s.id + local.id;
}

int take_many(int a, int b, int c, int d, int e, Small s, Pair p, int f,
              Small t)
{
    return a + b + c + d + e + s.id + p.id + f + t.id;
}

Small make_small(int id)
{
    return Small(id);
}

Pair make_pair(int id)
{
    return Pair(id);
}

Large make_large(int id)
{
    return Large(id);
}

Holder make_holder(int id)
{
    return Holder{Small(id)};
}

Owner make_owner(int *p)
{
    return Owner(p);
}

MoveOnly make_move_only(int id)
{
    return MoveOnly(id);
}

Small pass_through(Small s)
{
    return s;
}

Small named(int id)
{
    Small result(id);
    result.id += 1;
    return result;
}

Sink::Sink(Small s) : kept(s.id)
{
    event("in Sink", kept);
}

int Sink::member(Small s, Pair p)
{
    return kept + s.id + p.id;
}

int Sink::dynamic(Small s)
{
    return kept - s.id;
}

Taker taker()
{
    return take_small;
}

int calls_back()
{
    int sum = caller_takes(Small(700));
    event("after caller_takes", sum);
    Small made = caller_makes(710);
    sum += made.id;
    Pair back = caller_takes_pair(Pair(720));
    return sum + back.id;
}
