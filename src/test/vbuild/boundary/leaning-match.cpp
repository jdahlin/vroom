// missed: Crate is derived from one, where it is defined, which is not here
#include "leaning-derived.h"
template <typename T> int boxed(const Boxed<T> *);
char boxed(const void *);
int match(Crate *d)
{
    return sizeof(boxed(d));
}
