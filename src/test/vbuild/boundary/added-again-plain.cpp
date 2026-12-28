// failed: a header read again for the unit's target does not declare what
// its reading without one declared (plain::width is added.h's alone)
#define ADDED_WIDTH 4
#define ADDED_TARGET narrow
#include "added-target.h"
int widths()
{
    return narrow::width() + plain::width();
}
