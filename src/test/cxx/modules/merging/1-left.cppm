module;
#include "common.h"
#include "exported.h"
export module left;
export Shared make_left() { return {1, 2}; }
export Box<int> boxed() { return {9}; }
export lib::Inner inner() { return {5}; }
export int bump() { return ++lib::counter; }
