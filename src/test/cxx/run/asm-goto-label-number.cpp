//% skip when=os:emscripten why=its assembly is x86-64's or arm64's
/* The C test as C++: the C++ front end lowers asm statements itself, and refused these operands. */
#include "../../vcc/asm-goto-label-number.c"
