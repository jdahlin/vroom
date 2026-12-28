// shared: ... as it was
#define REPLACED 1
#include "defined-replaced.h"
int own_replaced_same() { return replaced() + REPLACED; }
