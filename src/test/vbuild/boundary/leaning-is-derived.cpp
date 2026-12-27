// missed: Drawn is derived from Root only where it is defined, which is not
// here
#include "leaning-derived.h"
int root(const other::Root *);
char root(const void *);
int is_derived(Drawn *d)
{
    return sizeof(root(d));
}
