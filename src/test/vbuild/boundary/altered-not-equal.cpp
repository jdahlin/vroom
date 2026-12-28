// missed: an operator!= leaves == unreversed
#include "altered-base.h"
bool own(n::Left a, n::Right b) { return b == a; }
