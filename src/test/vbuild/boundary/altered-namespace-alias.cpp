// missed: ill-formed alone, without the namespace alias
#include "altered-base.h"
int own() { return again::brought(1); }
