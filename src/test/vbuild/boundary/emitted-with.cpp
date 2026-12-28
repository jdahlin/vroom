// shared: it includes the part, and emits what the part has it emit
#include "emitted-part.h"
#include "added-a.h"
int with(int x)
{
    return a::twice(x) + emitted_started;
}
