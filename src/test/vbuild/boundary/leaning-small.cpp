// shared: a variable template's specialization that a file it does not include
// was the first to name
#include "leaning-small.h"
bool small()
{
    return is_small<int>;
}
