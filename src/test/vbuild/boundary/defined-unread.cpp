// shared: no file of the group's reads the macro, the unit does
/* boundary-flags: -DDEFINED_COMMON -DDEFINED_OWN=5 */
#include "defined-common.h"
#include "defined-plain.h"
int defined_unread() { return Plain{DEFINED_OWN}.twice() + common(); }
