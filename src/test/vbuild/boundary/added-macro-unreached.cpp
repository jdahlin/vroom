// shared: a macro of a file it does not include is not defined for it
#include "added-a.h"
#ifdef ADDED_B_LIMIT
int limit = ADDED_B_LIMIT;
#else
int limit = a::twice(2);
#endif
