/* vec_float_lanes.c with whole ymm registers */
#ifdef __x86_64__
#define LANES_TARGET __attribute__((target("avx2")))
#endif
#include "vec_float_lanes.c"
