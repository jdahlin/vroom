// shared: what it uses it includes
#include "added-a.h"
int one(int x)
{
    return a::twice(x) + a::sum({x, 1});
}
