// missed: a file it includes asks for the macro
/* boundary-flags: -DDEFINED_COMMON -DDEFINED_ASKED=2 */
#include "defined-asks.h"
int defined_asked() { return sizeof(Asks); }
