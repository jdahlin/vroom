// missed: the pragma waits for its declaration
#pragma redefine_extname wrapped renamed
#include "within-wraps.h"
int own_extname() { return wrapped(1); }
