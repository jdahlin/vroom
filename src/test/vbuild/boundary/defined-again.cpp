// missed: it prints a warning, that the command line's macro is defined again
/* boundary-flags: -DDEFINED_COMMON -DDEFINED_OWN=5 */
#include "defined-plain.h"
#define DEFINED_OWN 6
int defined_again() { return Plain{DEFINED_OWN}.twice(); }
