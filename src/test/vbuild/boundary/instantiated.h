// A file instantiates a template explicitly: a unit that does not include it
// has no such definition to emit
#include "altered-base.h"
template struct Here<int>;
