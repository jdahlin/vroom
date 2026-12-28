// missed: the pragma waits for its declaration
#pragma weak wrapped
#include "within-wraps.h"
int own_weak() { return wrapped(1); }
