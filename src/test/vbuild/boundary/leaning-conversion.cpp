// missed: Turned has one, where it is defined, which is not here
#include "leaning-derived.h"
int turned(long);
char turned(...);
int conversion(Turned &d)
{
    return sizeof(turned(d));
}
