// missed: a file it includes has the keyword that the command defines
/* boundary-flags: -DDEFINED_COMMON -Dprivate=public */
#include "defined-hidden.h"
int defined_keyword() { return Hidden().value; }
