// missed: in a template
#include "named-base.h"
template <class T> int with(T t)
{
    int (*own)(T) = g;
    return own(t);
}
int own() { return with(1); }
