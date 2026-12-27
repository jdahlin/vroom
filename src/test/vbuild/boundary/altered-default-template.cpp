// missed: ill-formed alone, without the default argument
#include "altered-base.h"
int own(Defaulted<> d) { return d.value; }
