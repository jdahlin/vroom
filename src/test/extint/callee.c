#include "types.h"
S add(S a, S b) { return a + b; }
U flip(U x) { return x ^ ((U)1 << (WIDTH - 1)); }
