// missed: the file is included by another path than vbuild's file has, and
// has its path in its text
#include "../boundary/ordered-name.h"
const char *name()
{
    return ordered_name();
}
