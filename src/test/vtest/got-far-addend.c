/* vtest: ok 0 */
/* An external symbol's address (through the GOT under -fPIE) plus an addend
   past a 32-bit immediate: added from a register, not `addq $imm64`. */
#include <stdint.h>
extern char **environ;
__attribute__((noinline)) uintptr_t far(void)
{
    return (uintptr_t)&environ + 0x500000000ull;
}
int main(void)
{
    return far() - (uintptr_t)&environ == 0x500000000ull ? 0 : 1;
}
