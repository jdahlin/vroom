// missed: other::seen is found through a base of Drawn, which is not
// defined here
#include "leaning-derived.h"
int through_base(Drawn *d)
{
    return seen(d);
}
