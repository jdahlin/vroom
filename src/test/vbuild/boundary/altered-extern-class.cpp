// missed: another file has it instantiated elsewhere, before its members
#include "altered-base.h"
int own() { return Elsewhere<int>().value(); }
