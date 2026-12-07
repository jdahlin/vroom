/* Loads folded into arithmetic: operand order, widths, and a result that
 * shares a register with the address. */
#include <stdio.h>

__attribute__((noinline)) static unsigned long wide(const unsigned long *p,
						    long i, unsigned long x)
{
	x += p[i];
	x = p[i + 1] - x;
	x -= p[i + 2];
	x &= p[i + 3];
	x |= p[i + 4];
	return p[i + 5] ^ x;
}

__attribute__((noinline)) static unsigned narrow(const unsigned *p, long i,
						 unsigned x)
{
	x ^= p[i];
	x = p[i + 1] - x;
	x -= p[i + 2];
	return x + p[x & 7];
}

__attribute__((noinline)) static unsigned chase(const unsigned *p, unsigned i)
{
	for (int n = 0; n < 100; n++)
		i = (i + p[i & 15]) ^ p[(i >> 3) & 15];
	return i;
}

int main(void)
{
	unsigned long w[16];
	unsigned n[16];

	for (int i = 0; i < 16; i++) {
		w[i] = 0x9e3779b97f4a7c15UL * (unsigned)(i + 1);
		n[i] = 0x9e3779b9u * (unsigned)(i + 3);
	}
	for (int i = 0; i < 8; i++)
		printf("%lx %x %x\n", wide(w, i, 12345UL * (unsigned)i),
		       narrow(n, i, 777u * (unsigned)i), chase(n, (unsigned)i));
	return 0;
}
