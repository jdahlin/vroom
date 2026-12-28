// missed: ill-formed alone, without the using-declaration
#include "altered-base.h"
int own(Brought *b) { return b->value; }
