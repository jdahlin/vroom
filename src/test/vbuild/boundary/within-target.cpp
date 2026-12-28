// missed: compiled for another CPU
#pragma clang attribute push(__attribute__((target("avx2"))), apply_to = function)
#include "within-plain.h"
#pragma clang attribute pop
unsigned long own_target = sizeof(Plain);
int call_target() { return twice(2); }
