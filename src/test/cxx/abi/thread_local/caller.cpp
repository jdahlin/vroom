#include <stdio.h>

#include "shared.h"

int caller_next()
{
    return 21;
}
thread_local int caller_dynamic = caller_next() * 2;

int main()
{
    int bad = 0;
    bad += callee_dynamic != 7;
    bad += callee_object.v != 7;
    bad += callee_plain != 3;
    bad += &callee_reference != &callee_object;
    bad += ns::n != 11;
    bad += Holder::member.v != 7;
    shared_inline.v++;
    callee_object.v++;
    bad += callee_check();
    printf("bad=%d made=%d\n", bad, made);
    return bad != 0;
}
