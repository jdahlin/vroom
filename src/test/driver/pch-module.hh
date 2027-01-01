#pragma once
#include <system.h>
#define FROM_MACRO 4
struct Precompiled { int value; };
inline int precompiled(Precompiled p) { return p.value + FROM_MACRO; }
