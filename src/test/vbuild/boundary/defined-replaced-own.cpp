// missed: the macro is redefined, which is a warning
#define REPLACED 5
#include "defined-replaced.h"
int own_replaced() { return replaced() + REPLACED; }
