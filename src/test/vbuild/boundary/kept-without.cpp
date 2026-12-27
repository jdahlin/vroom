// missed: only the header that it does not include makes a class of the template, whose member
// would be emitted
#include "kept-class.h"
int kept_without(int x)
{
    return x;
}
