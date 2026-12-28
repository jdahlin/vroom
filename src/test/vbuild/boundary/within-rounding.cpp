// missed: constants are evaluated otherwise
#pragma STDC FENV_ROUND FE_UPWARD
#include "within-plain.h"
unsigned long own_rounding = sizeof(Plain);
int call_rounding() { return twice(2); }
