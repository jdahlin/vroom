/*% skip when=os:emscripten why=_Float16 and __bf16 are not supported on WebAssembly, in clang and in vcc */
/* vec_float_lanes.c with whole ymm registers */
#ifdef __x86_64__
#define LANES_TARGET __attribute__((target("avx2")))
#endif
#include "vec_float_lanes.c"
