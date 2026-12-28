// missed: the file pops what the unit pushed
#define WITHIN_VALUE 1
#pragma push_macro("WITHIN_VALUE")
#undef WITHIN_VALUE
#define WITHIN_VALUE 2
#include "within-pops.h"
int own_macro_pushed() { return WITHIN_VALUE + popped(); }
