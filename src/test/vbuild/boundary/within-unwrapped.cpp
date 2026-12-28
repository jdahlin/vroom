// missed: read in extern "C", and here not
#include "within-wrapped.h"
int own_unwrapped() { return wrapped(1); }
