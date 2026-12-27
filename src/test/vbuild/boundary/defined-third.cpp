// shared: the command that most of the group have
/* boundary-flags: -DDEFINED_COMMON */
#include "defined-common.h"
#include "defined-asks.h"
int defined_third() { return common() + int(sizeof(Asks)); }
