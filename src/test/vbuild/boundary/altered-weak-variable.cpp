// missed: another declaration makes it weak
#include "altered-base.h"
int *own() { return &weak_variable; }
