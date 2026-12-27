// missed: another file makes weak what its header defines
#include "altered-defined.h"
int own() { return weak_defined; }
