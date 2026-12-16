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

/* values read after a loop that goes: computed from the number of rounds */
NI static void finals(int a, int b, int step)
{
	int i, j, s = 5, t = 100;
	long w = -7;

	for (i = a; i < b; i++) {
		s += step;
		t -= 3;
		w += 1000000000L;
	}
	printf("slt %d %d %d %ld\n", i, s, t, w);
	for (j = b, s = 0; j > a; --j)
		s += step;
	printf("sgt %d %d\n", j, s);
}

NI static void unsigned_finals(unsigned a, unsigned b)
{
	unsigned i, s = 1;
	unsigned long w = 0;

	for (i = a; i < b; i++)
		s += 7, w += 3;
	printf("ult %u %u %lu\n", i, s, w);
}

/* i != n: from any start, round the type */
NI static unsigned ne_finals(unsigned a, unsigned b)
{
	unsigned s = 0;

	for (; a != b; a++)
		s += 2;
	return s + a;
}

NI static long wide(long n)
{
	long i;
	int s = 0;

	for (i = 0; i < n; i++)
		s += 5;
	return i * 100 + s;
}

int main(void)
{
	static const int bounds[] = { -2147483647 - 1, -1, 0, 1, 7, 1000 };

	for (unsigned k = 0; k < sizeof bounds / sizeof *bounds; k++) {
		int n = bounds[k];

		g = 0;
		printf("%d %d %d %d\n", dead(n), counted(n), stored(n), read_volatile(n));
	}
	for (unsigned k = 0; k < sizeof bounds / sizeof *bounds; k++) {
		int n = bounds[k];

		if (n < -1000)
			n = -1000;
		finals(-3, n, 2);
		finals(n, 4, -1);
		printf("%ld\n", wide(n));
	}
	finals(2147483600, 2147483647, 0);
	finals(-2147483647 - 1, -2147483600, 1);
	unsigned_finals(0, 0);
	unsigned_finals(4294967000u, 4294967295u);
	unsigned_finals(9u, 3u);
	printf("%u %u\n", ne_finals(4294967290u, 3u), ne_finals(5u, 5u));
	wraps(4294967290u, 3u);
	puts("ok");
	return 0;
}
