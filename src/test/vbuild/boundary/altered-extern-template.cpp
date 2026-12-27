// missed: another file has it instantiated elsewhere
#include "altered-base.h"
int own() { Elsewhere<int> s; return s.value(); }
