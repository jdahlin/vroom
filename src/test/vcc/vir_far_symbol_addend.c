/*% skip when=arch:wasm32 why=an address past the 4 GiB there are (wasm-ld aborts on it) */
/* A symbol's address with an addend past a 32-bit displacement (x86-64:
   not one lea; VIR adds it from a register). */
#include <stdio.h>
#include <stdint.h>
char big[16];
__attribute__((noinline)) uintptr_t far(void)
{
	return (uintptr_t)&big[0] + 0x500000000ull;
}
__attribute__((noinline)) uintptr_t near_below(void)
{
	return (uintptr_t)&big[0] - 0x7fff0000ull;
}
int main(void)
{
	printf("%llx\n", (unsigned long long)(far() - (uintptr_t)big));
	printf("%llx\n", (unsigned long long)((uintptr_t)big - near_below()));
	return 0;
}
