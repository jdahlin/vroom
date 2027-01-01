// a precompiled header before `module;`: its declarations are the global module's, here and for who imports
module;
#include "pch-module-fragment.h"
export module behind;
export int of_header(Precompiled p) { return precompiled(p) + fragment(); }
export Precompiled made(int value) { return {value}; }
int of_implementation();
export int all() { return of_implementation(); }
