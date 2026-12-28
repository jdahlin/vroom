// missed: its warnings are asked for here
#pragma GCC diagnostic push
#pragma GCC diagnostic warning "-Wpadded"
#include "within-plain.h"
#pragma GCC diagnostic pop
unsigned long own_diagnostic = sizeof(Plain);
int call_diagnostic() { return twice(2); }
