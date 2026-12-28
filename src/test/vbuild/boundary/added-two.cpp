// shared: two of the files, the second after a declaration of its own
#include "added-b.h"
int before(int x)
{
    return b::thrice(x) + ADDED_B_LIMIT;
}
#include "added-a.h"
int two(int x)
{
    return a::twice(before(x));
}
