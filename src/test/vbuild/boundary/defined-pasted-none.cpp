// shared: no macro has the name that the file it includes makes
/* boundary-flags: -DDEFINED_COMMON */
#include "defined-pastes.h"
int defined_pasted_none() { return calls_pasted(); }
