// missed: the server has instantiated Size<Late> with a Late that is defined
#include "leaning-late.h"
int kept_class()
{
    return Size<Late>::known;
}
