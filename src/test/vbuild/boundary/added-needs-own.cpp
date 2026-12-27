// shared: the unit reads the file itself, then a header that includes it again
#define ADDED_NEED_A
#include "added-needs.h"
#include "added-wide.h"
int needs_own()
{
    return asked_both() + ADDED_HAS_B;
}
