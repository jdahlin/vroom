/* delete-loops: loops with nothing to do go; a value read after a loop, an effect in it and a
 * counter that wraps are kept.  The bounds are zero, negative and at the types' ends. */
#include <stdio.h>
#define NI __attribute__((noinline))

int g;
volatile int vg = 1;

NI static int dead(int n)
{
	int s = 0;

	for (int i = 0; i < n; i++)
		s += i;
	for (int i = 0; i < n; i++)
		for (int j = 0; j < i; j++)
			;
	while (n > 0)
		--n;
	return n;
}

NI static int counted(int n)
{
	int i;

	for (i = 0; i < n; i++)
		;
	return i;
}

NI static int stored(int n)
{
	for (int i = 0; i < n; i++)
		g = i + 1;
	return g;
}

NI static int read_volatile(int n)
{
	int rounds = 0;

	for (int i = 0; i < n; i++, rounds++)
		(void)vg;
	return rounds;
}

/* ends only after i wraps */
NI static void wraps(unsigned i, unsigned n)
{
	for (; i != n; i++)
		;
}

int main(void)
{
	static const int bounds[] = { -2147483647 - 1, -1, 0, 1, 7, 1000 };

	for (unsigned k = 0; k < sizeof bounds / sizeof *bounds; k++) {
		int n = bounds[k];

		g = 0;
		printf("%d %d %d %d\n", dead(n), counted(n), stored(n), read_volatile(n));
	}
	wraps(4294967290u, 3u);
	puts("ok");
	return 0;
}
