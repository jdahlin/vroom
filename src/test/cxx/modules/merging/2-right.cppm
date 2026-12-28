module;
#include "common.h"
export module right;
import left;
export int take(Shared s) { return measure(s) + make_left().a; }
export int unbox(Box<int> b) { return b.get() + row_1(); }
