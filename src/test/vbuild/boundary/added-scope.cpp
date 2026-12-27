// missed: the file is included inside a namespace
namespace wrapped
{
#include "added-a.h"
}
int scope(int x)
{
    return wrapped::a::twice(x);
}
