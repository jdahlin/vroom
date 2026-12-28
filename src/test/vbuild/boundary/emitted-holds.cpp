// shared: it makes its own object of the template's class, and none of the header's that it does not include
#include "emitted-holder.h"
int holds()
{
    Holder<int> held;
    return held.value();
}
