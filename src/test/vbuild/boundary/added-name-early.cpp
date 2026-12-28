// failed: b::thrice is used before the file that declares it is included
#include "added-a.h"
int early(int x)
{
    return b::thrice(a::twice(x));
}
#include "added-b.h"
