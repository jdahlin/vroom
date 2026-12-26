/* cxx-run-requires: os!=windows */
/* (a long is of four bytes there) */
/* The C test as C++: the C++ front end lowers asm statements itself, and refused these operands. */
#include "../../vcc/asm-operand-kinds.c"
