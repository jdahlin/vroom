// shared: the same macro as another's, with another value, and an empty one
/* boundary-flags: -DDEFINED_EMPTY= -DDEFINED_OWN=(6+1) -DDEFINED_COMMON=1 */
#include "defined-common.h"
#include "defined-plain.h"
int defined_value() { return Plain{DEFINED_OWN DEFINED_EMPTY}.twice() + common(); }
