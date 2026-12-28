//% skip when=os:emscripten why=inline assembly of x86-64 and arm64
/* The C test as C++, whose front end lowers asm statements itself: "X" of a class was an internal error. */
#include "../../vcc/asm-tied-values.c"
