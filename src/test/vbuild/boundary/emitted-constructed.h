// What makes objects of classes with virtual functions: one of its own, and one
// of a template of another file
#pragma once
#include "emitted-holder.h"
struct Constructed : Held {
    int value() override
    {
        return 2;
    }
};
inline int constructed_value()
{
    Constructed own;
    Holder<Constructed> held;
    return own.value() + held.value();
}
