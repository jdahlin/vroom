// shared: the files that read the macros are not included
/* boundary-flags: -DDEFINED_COMMON -DDEFINED_ASKED=2 -DDEFINED_NAMED=other */
#include "defined-plain.h"
int defined_elsewhere() { return Plain{DEFINED_ASKED}.twice(); }
