// shared: one header compiled for two targets of the unit's, which reads it
// itself each time
#define ADDED_WIDTH 4
#define ADDED_TARGET narrow
#include "added-target.h"
#undef ADDED_WIDTH
#define ADDED_WIDTH 8
#define ADDED_TARGET wide
#include "added-target.h"
int widths()
{
    return narrow::width() + wide::width();
}
