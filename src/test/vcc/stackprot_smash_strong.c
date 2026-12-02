/* -fstack-protector-strong: a function that writes past its local array calls __stack_chk_fail
   before it returns (the canary between the array and the saved frame). */
/* vcc-flags: -fstack-protector-strong */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* the bare test runtime has no guard: one here, weak, as a libc's */
__attribute__((weak)) unsigned long __stack_chk_guard = 0x5a17c0dedeadbeefUL;

void __stack_chk_fail(void)
{
	printf("stack smashing caught\n");
	exit(0);
}

/* (through a volatile pointer: no compiler may see the overflow) */
static void *(*volatile fill)(void *, int, size_t) = memset;

__attribute__((noinline)) static int smash(size_t n)
{
	char buf[16];

	fill(buf, 'A', n);
	return buf[0] + buf[15];
}

int main(void)
{
	printf("in bounds %d\n", smash(16));
	smash(48);
	printf("not caught\n");
	return 1;
}
