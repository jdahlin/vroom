    .text
    .globl entry
    .type entry, %function
entry:
    mov w0, #6
    ret
    .size entry, . - entry
