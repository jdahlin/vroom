/* x64.S: preprocessed, then assembled. */
#include "part.h"
    .text
    .globl entry
    .type entry, @function
entry:
    movl $TWICE(SCALE), %eax
    ret
    .size entry, . - entry
    .section .note.GNU-stack,"",@progbits
