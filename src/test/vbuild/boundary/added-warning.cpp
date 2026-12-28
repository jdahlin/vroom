// missed: it prints, with the includes that lead there
#include "added-a.h"
#warning from the unit
int warned(int x)
{
    return a::twice(x);
}
