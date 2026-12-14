/* vcc-requires: os=linux */  /* LP64: long is 64 bits (the Windows target is LLP64) */
/* Two constant additions are one, wrapping included, and a constant in an index sum is a
 * displacement when the element is scaled: read, written and updated through the same address
 * (the shared indexed part), negative and large indices, a sum and a difference. */
#include <stdio.h>

typedef struct {
	unsigned short fc;
	unsigned short dl;
} ct;

struct S {
	long pad;
	ct dyn[1200];
	unsigned long wide[64];
	unsigned char tag[256];
};

static __attribute__((noinline)) unsigned wrap(unsigned x)
{
	return (x + 0x7ffffff0u) + 0x20u;
}

static __attribute__((noinline)) int mixed(int x)
{
	return (x + 300) + -299;
}

static __attribute__((noinline)) long wrap64(long x)
{
	return (x + 0x7ffffffffffffff0L) + 0x20L;
}

static __attribute__((noinline)) void tally(struct S *s, int i)
{
	s->dyn[i + 257].fc++;
	s->dyn[i - 3].dl += 5;
}

/* a difference, bytes (no scale) and the same address twice */
static __attribute__((noinline)) unsigned bytes(struct S *s, int i)
{
	s->tag[i + 5] += 3;
	return s->tag[i - 4] + s->tag[i + 5];
}

static __attribute__((noinline)) unsigned long both(struct S *s, int i, unsigned long v)
{
	unsigned long old = s->wide[i + 7];

	s->wide[i + 7] = old + v;
	return s->wide[i - 2] + old + s->wide[i - 3 + 1 - 1];
}

/* The loops below have a constant trip count and a body if-conversion makes straight-line, so
 * they are unrolled and simplified on VIR (row simplify-unrolled): the chain of constants in
 * each iteration is the simplifier's.  chain_loop's constants sum past 32 bits. */
static __attribute__((noinline)) unsigned chain_loop(unsigned x, unsigned *out)
{
	unsigned total = 0;

	for (int i = 0; i < 4; i++) {
		unsigned y = (x + 0x7ffffff0u) + 0x20u;

		if (y & 1)
			total += y;
		x = y;
		out[i] = y;
	}
	return total;
}

/* (x + 2000000000) + 2000000000 does not overflow for x = -2000000000, though the constants'
 * sum does: the extension of the chain is 2000000000 (a sum with a wrongly kept no-overflow
 * promise would be extended from x) */
static __attribute__((noinline)) long chain_loop_wide(int x, long *out)
{
	long total = 0;

	for (int i = 0; i < 3; i++) {
		int y = (x + 2000000000) + 2000000000;

		if (y > 0)
			total += y;
		out[i] = (long)y + i;
		x = x + 1;
	}
	return total;
}

/* the chain as an index: large constants of opposite signs (their sum is 1), x + 1 in the end,
 * with every intermediate sum and the index in range */
static __attribute__((noinline)) int chain_index(int x, const int *table)
{
	int total = 0;

	for (int i = 0; i < 3; i++) {
		int y = (x + 2000000000) + -1999999999;

		total += table[y];
		if (y & 1)
			total ^= i;
		x = x + 1;
	}
	return total;
}

int main(void)
{
	static struct S s;
	unsigned long sum = 0;

	{
		/* (the inputs keep every signed sum in range) */
		unsigned w0 = wrap(0), w1 = wrap(0xfffffff0u);
		int m0 = mixed(5), m1 = mixed(0x7fffffff - 300);
		long l0 = wrap64(-32);

		printf("%u %u %d %d %ld\n", w0, w1, m0, m1, l0);
	}
	for (int i = 3; i < 900; i += 7) {
		tally(&s, i);
		tally(&s, i);
	}
	for (int i = 0; i < 1200; i++)
		sum = sum * 31 + s.dyn[i].fc * 3 + s.dyn[i].dl;
	for (int i = 3; i < 50; i += 3)
		sum += both(&s, i, i * 1000UL);
	for (int i = 4; i < 250; i += 5)
		sum += bytes(&s, i) * 7 + s.tag[i];
	printf("%lu\n", sum);
	{
		unsigned out[4];
		long wide[3];
		static const int arr[3] = {1000, 20000, 300000};
		/* (each helper is called before its output is read) */
		int index_total = chain_index(-1, arr);
		unsigned t1 = chain_loop(1, out);
		unsigned o0 = out[0], o1 = out[1], o2 = out[2], o3 = out[3];
		unsigned t2 = chain_loop(0xfffffff0u, out);
		unsigned p3 = out[3];
		long t3 = chain_loop_wide(-2000000000, wide);

		printf("%d\n", index_total);
		printf("%u %u %u %u %u\n", t1, o0, o1, o2, o3);
		printf("%u %u\n", t2, p3);
		printf("%ld %ld %ld %ld\n", t3, wide[0], wide[1], wide[2]);
	}
	return 0;
}
