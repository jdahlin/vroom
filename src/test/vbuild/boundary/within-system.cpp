// missed: a system header of the unit includes it
#include "within-own-system.h"
unsigned long own_system = sizeof(Plain);
int call_system() { return twice(2); }
