// shared: Drawn is derived from no Boxed, defined or not
#include "leaning-derived.h"
template <typename T> int boxed(const Boxed<T> *);
char boxed(const void *);
int no_match(Drawn *d)
{
    return sizeof(boxed(d));
}
