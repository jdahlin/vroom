/* the library of link-darwin-shared-main.cpp; as a bundle, what it opens */
#include "link-darwin-shared.h"

#include <stdexcept>

Shape::~Shape() = default;

int exported_value = 41;
thread_local int per_thread = 5;

__attribute__((visibility("hidden"))) int hidden_seven()
{
    return 7;
}

int library_counter()
{
    return counter();
}
int *library_shared_variable()
{
    return &shared_variable;
}
int *library_per_thread()
{
    return &per_thread;
}
int (*library_counter_address())()
{
    return counter;
}
void library_throw(int which)
{
    if (which == 1)
        throw Failure{hidden_seven()};
    if (which == 2)
        {
        Wrapped<int> wrapped;
        wrapped.value = 12;
        throw wrapped;
    }
    throw std::runtime_error("from the library");
}

extern "C" int plugin_entry(int x)
{
    return x + hidden_seven();
}
