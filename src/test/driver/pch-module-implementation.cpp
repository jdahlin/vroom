// ... before an implementation unit, whose interface has the header too
module;
#include "pch-module-fragment.h"
module behind;
int of_implementation() { return precompiled({1}) + fragment(); }
