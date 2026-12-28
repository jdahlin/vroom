// shared: the unit has the same around it
extern "C" {
#include "within-wrapped.h"
}
int own_wraps_alike() { return wrapped(1); }
