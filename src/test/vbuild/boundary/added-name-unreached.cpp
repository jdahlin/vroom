// failed: b::thrice is declared by a file it does not include
#include "added-a.h"
int name(int x)
{
    return b::thrice(a::twice(x));
}
