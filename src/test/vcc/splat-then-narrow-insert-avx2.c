/* splat-then-narrow-insert.c with VEX instructions */
#ifdef __x86_64__
#define LANES_TARGET __attribute__((target("avx2")))
#endif
#include "splat-then-narrow-insert.c"
