/* vcc-requires: os=linux */  /* LP64: long is 64 bits (the Windows target is LLP64) */
/* A load after a join reads what an earlier load or store of its bytes left unless something
 * wrote them on a path between: the writers of a sibling branch, which no path passes, do not
 * count (zlib's send_bits), the ones on a path do, whether they alias (a pointer argument
 * that is the same object), are atomic or volatile.  Each function starts with a loop of
 * constant trip count whose body if-conversion made straight-line, so that it is unrolled and
 * the function simplified on VIR (row simplify-unrolled), where far loads are forwarded.
 * The aliasing calls make a wrongly forwarded load show. */
#include <stdio.h>

#define MIX(acc, n)                          \
	for (int i = 0; i < 4; i++) {        \
		int y = (n) + i;             \
		if (y & 1)                   \
			(acc) += y;          \
	}

/* the store of the sibling branch is no writer of the second load's bytes */
static __attribute__((noinline)) long sibling(long *a, char *other, int c)
{
	long tally = 0;

	MIX(tally, c);
	long x = *a;
	if (c & 1) {
		*other = 1;
		return x + tally;
	}
	return x + *a + tally;
}

/* the store is on the path to the second load, and may be to its bytes */
static __attribute__((noinline)) long on_path(long *a, char *other, int c)
{
	long tally = 0;

	MIX(tally, c);
	long x = *a;
	if (c & 1)
		*other = 1;
	return x * 3 + *a + tally;
}

/* a store defines its bytes for the loads after the join... */
static __attribute__((noinline)) long stored(int *a, int *other, int v, int c)
{
	long tally = 0;

	MIX(tally, c);
	*a = v + 1;
	if (c & 1)
		*other = v + 2; /* ...unless a path writes them */
	return *a + (int)tally;
}

/* the same base at another offset: not the bytes; a byte inside them: the bytes */
static __attribute__((noinline)) long stored_clear(int *a, int v, int c)
{
	long tally = 0;

	MIX(tally, c);
	*a = v + 1;
	if (c & 1)
		a[1] = v + 2;
	return *a + (int)tally;
}

static __attribute__((noinline)) long overlap(int *a, int v, int c)
{
	long tally = 0;

	MIX(tally, c);
	*a = v + 1;
	if (c & 1)
		((char *)a)[1] = 0x55;
	return *a + (int)tally;
}

/* an atomic store is a writer on the path, and a store of the same bytes first */
static __attribute__((noinline)) long atomic_path(int *a, int c)
{
	long tally = 0;

	MIX(tally, c);
	int x = *a;
	if (c & 1)
		__atomic_store_n(a, 77, __ATOMIC_RELAXED);
	return x * 3 + *a + tally;
}

static __attribute__((noinline)) long atomic_first(int *a, int v, int c)
{
	long tally = 0;

	MIX(tally, c);
	__atomic_store_n(a, v + 1, __ATOMIC_SEQ_CST);
	if (c & 1)
		*(volatile char *)a ^= 0x40; /* (as another thread would) */
	return *a + (int)tally;
}

static __attribute__((noinline)) long volatile_first(int *a, int v, int c)
{
	long tally = 0;

	MIX(tally, c);
	*(volatile int *)a = v + 1;
	if (c & 1)
		*(volatile char *)a ^= 0x40;
	return *a + (int)tally;
}

int main(void)
{
	long cell[2] = {100, 200};
	int ints[4] = {1, 2, 3, 4};
	unsigned long sum = 0;

	for (int c = 0; c < 4; c++) {
		sum = sum * 131 + (unsigned long)sibling(&cell[0], (char *)&cell[1], c);
		sum = sum * 131 + (unsigned long)sibling(&cell[0], (char *)&cell[0], c);
		sum = sum * 131 + (unsigned long)on_path(&cell[0], (char *)&cell[1], c);
		sum = sum * 131 + (unsigned long)on_path(&cell[0], (char *)&cell[0], c);
		sum = sum * 131 + (unsigned long)stored(&ints[0], &ints[1], 10 + c, c);
		sum = sum * 131 + (unsigned long)stored(&ints[0], &ints[0], 10 + c, c);
		sum = sum * 131 + (unsigned long)stored_clear(&ints[0], 20 + c, c);
		sum = sum * 131 + (unsigned long)overlap(&ints[0], 25 + c, c);
		sum = sum * 131 + (unsigned long)atomic_path(&ints[2], c);
		sum = sum * 131 + (unsigned long)atomic_first(&ints[3], 30 + c, c);
		sum = sum * 131 + (unsigned long)volatile_first(&ints[3], 40 + c, c);
	}
	printf("%lx %ld %ld %d %d %d %d\n", sum, cell[0], cell[1], ints[0], ints[1], ints[2], ints[3]);
	return 0;
}
