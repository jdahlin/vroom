// shared: the macro of a name in the file is not one any more when it is included
#define twice thrice
int thrice()
{
    return 3;
}
#undef twice
#include "added-a.h"
int four = a::twice(2) + thrice();
