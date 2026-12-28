// missed: declared hidden
#pragma GCC visibility push(hidden)
#include "within-plain.h"
#pragma GCC visibility pop
unsigned long own_visibility = sizeof(Plain);
int call_visibility() { return twice(2); }
