// shared: ... and then the one that asks for more
#include "added-narrow.h"
#include "added-wide.h"
int needs_both()
{
    return asked_one() + asked_both() + ADDED_HAS_B;
}
