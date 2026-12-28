// missed: the same of a macro that the unit defines itself
/* boundary-flags: -DDEFINED_COMMON */
#define DEFINED_PASTED own
#include "defined-pastes.h"
int defined_pasted_own() { return calls_pasted(); }
