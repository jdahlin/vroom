// shared: it does not include the part, and emits none of what the part has it
// emit
#include "added-a.h"
int without(int x)
{
    return a::twice(x);
}
