#include "shared.h"

int made;
Counted::Counted() : v(7)
{
    made++;
}
thread_local Counted callee_object;
thread_local int callee_dynamic = callee_object.v;
thread_local int callee_plain = 3;
thread_local Counted &callee_reference = callee_object;
namespace ns {
thread_local int n = callee_dynamic + 4;
}
thread_local Counted Holder::member;

int callee_check()
{
    int bad = 0;
    bad += shared_inline.v != 8;
    bad += callee_object.v != 8;
    bad += caller_dynamic != 42;
    return bad;
}
