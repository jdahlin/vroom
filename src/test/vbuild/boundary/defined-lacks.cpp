// missed: a file it includes asks for the macro that most have
/* boundary-flags: -DDEFINED_OTHER */
#include "defined-common.h"
int defined_lacks() { return common(); }
