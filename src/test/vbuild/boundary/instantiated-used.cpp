// missed: another file instantiates it
#include "altered-base.h"
int own() { Here<int> s; return s.value(); }
