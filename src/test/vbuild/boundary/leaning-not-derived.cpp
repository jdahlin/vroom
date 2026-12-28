// shared: Drawn is not derived from Shape, defined or not
#include "leaning-derived.h"
struct Shape {
};
int shape(const Shape *);
char shape(const void *);
int not_derived(Drawn *d)
{
    return sizeof(shape(d));
}
