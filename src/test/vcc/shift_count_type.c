/* vcc-requires: os=linux */  /* LP64: long is 64 bits (the Windows target is LLP64) */
/* Shifts whose count has another width than the value, with the count's upper
 * bits set where the language allows it (VIR's shift-counts pass). */
#include <stdio.h>

__attribute__((noinline)) static unsigned long wide(unsigned long x, unsigned n)
{
	return (x << n) ^ (x >> n) ^ (unsigned long)((long)x >> n);
}

__attribute__((noinline)) static unsigned narrow(unsigned x, unsigned long n)
{
	return (x << n) ^ (x >> n) ^ (unsigned)((int)x >> n);
}

__attribute__((noinline)) static unsigned long byte(unsigned long x,
						    unsigned long n)
{
	return x >> (unsigned char)n;
}

int main(void)
{
	volatile unsigned long x = 0x8123456789abcdefUL;

	for (unsigned n = 0; n < 32; n++)
		printf("%lx %x %lx\n", wide(x, n + 31),
		       narrow((unsigned)x, (unsigned long)n),
		       byte(x, 0xab00UL + n * 2));
	return 0;
}
