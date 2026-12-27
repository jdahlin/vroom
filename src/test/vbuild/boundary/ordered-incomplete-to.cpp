// missed: Area is not defined here, so not known to be made of an int
#include "ordered-a.h"
int taken(const Area &);
int taken(...);
int called()
{
    return taken(1);
}
