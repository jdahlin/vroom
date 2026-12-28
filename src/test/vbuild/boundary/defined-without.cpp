// shared: the unit is without the macro that most have, and sees it so
#include "defined-plain.h"
#ifdef DEFINED_COMMON
#error the macro is another command's
#endif
int defined_without() { return Plain{4}.twice(); }
