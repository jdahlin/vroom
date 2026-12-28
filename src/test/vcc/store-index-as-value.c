/* p[i] = i, i unsigned: the store reads the widened i as its value and as its index.  The copy in front
   of it was forwarded to the value alone and taken away, so the index was whatever the register held. */
#include <stdio.h>

#define NEW __attribute__((noinline))

NEW static void longs(long *d, const long *a, unsigned n)
{
	for (unsigned i = 0; i < n; i++) {
		d[i] = i;
		d[i + 20] = a[i + 3];
	}
}

NEW static void ints(int *d, const int *a, unsigned n)
{
	for (unsigned i = 0; i < n; i++) {
		d[i] = (int)i;
		d[i + 20] = a[i + 3];
	}
}

NEW static void bytes(unsigned char *d, unsigned n)
{
	for (unsigned i = 0; i < n; i++) {
		d[i] = (unsigned char)i;
		d[i + 20] = 1;
	}
}

/* (the base as the value) */
NEW static void own_address(void **d, unsigned n)
{
	for (unsigned i = 0; i < n; i++) {
		d[i] = d;
		d[i + 20] = 0;
	}
}

int main(void)
{
	static long l[40], la[40];
	static int w[40], wa[40];
	static unsigned char b[40];
	static void *p[40];
	int wrong = 0;

	for (int i = 0; i < 40; i++)
		la[i] = wa[i] = i * 7;
	longs(l, la, 20);
	ints(w, wa, 20);
	bytes(b, 20);
	own_address(p, 20);
	for (int i = 0; i < 20; i++) {
		wrong += l[i] != i || l[i + 20] != la[i + 3];
		wrong += w[i] != i || w[i + 20] != wa[i + 3];
		wrong += b[i] != i || b[i + 20] != 1;
		wrong += p[i] != (void *)p || p[i + 20] != 0;
	}
	printf("%d wrong\n", wrong);
	return 0;
}
