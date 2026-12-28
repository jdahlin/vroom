// missed: another file makes weak what its header calls
#include "altered-called.h"
int own() { return calls_weak(); }
