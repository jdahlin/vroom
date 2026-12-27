// missed: a file it includes makes the macro's name of two parts
/* boundary-flags: -DDEFINED_COMMON -DDEFINED_PASTED=pasted */
#include "defined-pastes.h"
int defined_pasted() { return calls_pasted(); }
