/* A dense switch as a jump table: bounds check, then jmp *(table + 4 * index) with
 * label-difference words after the jump (in .text, no relocations). */
#include "x64-internal.h"
