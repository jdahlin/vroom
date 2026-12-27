// missed: a deduction guide of another file is chosen
#include "altered-base.h"
int own() { Guided g(1); return g.size(); }
