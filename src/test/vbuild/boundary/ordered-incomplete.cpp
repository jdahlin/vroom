// missed: Shape is not defined here, so not known to have a base: the
// function called is the one of void *
#include "ordered-a.h"
struct Base;
int taken(Base *);
int taken(void *);
int called(Shape *s)
{
    return taken(s);
}
