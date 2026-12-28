// missed: a file it includes has the macro's name in its text
/* boundary-flags: -DDEFINED_COMMON -DDEFINED_NAMED=renamed */
#include "defined-names.h"
int defined_named() { return renamed(); }
