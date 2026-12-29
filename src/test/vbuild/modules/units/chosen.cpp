module;
#if 0
#include "none.h"
#endif
module list;
#ifndef NEVER
import :node;
#endif
int chosen() { return first ? first->most() : size(); }
