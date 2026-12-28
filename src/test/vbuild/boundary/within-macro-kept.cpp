// shared: no file pops what is pushed here
#define WITHIN_OWN 1
#pragma push_macro("WITHIN_OWN")
#include "within-plain.h"
#pragma pop_macro("WITHIN_OWN")
int own_macro_kept() { return twice(WITHIN_OWN); }
