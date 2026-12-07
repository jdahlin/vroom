/* A pointer or integer addition of a scaled index that is not a memory access's address
 * (the value joins two paths, as zlib's inflate_fast `here`): one lea with the scale on
 * x86-64.  Each element size 1, 2, 4, 8 and a multiplier that is not a scale (3, 5) is
 * checked, so a wrong scale or a scale taken where it must not be gives another address. */
#include <stdio.h>

typedef struct {
	unsigned char op, bits;
	unsigned short val;
} code;

static __attribute__((noinline)) unsigned decode(const code *lcode, const unsigned char *in,
						 unsigned long hold, unsigned mask, int n)
{
	unsigned s = 0;
	const code *here = lcode + (hold & mask);

	while (n--) {
		s += here->val;
		hold >>= here->bits;
		if (here->op & 16)
			here = lcode + (*in++ & mask);
		else
			here = lcode + (hold & mask);
	}
	return s;
}

#define SCALED(name, scale)                                                                 \
	static __attribute__((noinline)) unsigned long name(unsigned long base, unsigned long i, \
							    int pick, unsigned long other)           \
	{                                                                                   \
		unsigned long a;                                                            \
		if (pick)                                                                   \
			a = base + (i & 0xff) * (scale);                                    \
		else                                                                        \
			a = other;                                                          \
		return a + 1;                                                               \
	}

SCALED(scale1, 1)
SCALED(scale2, 2)
SCALED(scale4, 4)
SCALED(scale8, 8)
SCALED(scale3, 3)
SCALED(scale5, 5)

static __attribute__((noinline)) unsigned long shifted(unsigned long base, unsigned long i, int pick,
						       unsigned long other)
{
	unsigned long a;

	if (pick)
		a = base + ((i & 0xff) << 3);
	else
		a = other;
	return a ^ 7;
}

int main(void)
{
	code table[256];
	unsigned char in[64];
	int fail = 0;

	for (unsigned i = 0; i < 256; i++) {
		table[i].op = 0;
		if (i % 5 == 0)
			table[i].op = 16;
		table[i].bits = 1 + (i % 3);
		table[i].val = i * 37 + 11;
	}
	for (unsigned i = 0; i < sizeof in; i++)
		in[i] = i * 13 + 5;
	unsigned expected = 0, hold = 0x5a5a5a5a, state = 0;
	{
		/* the same walk as decode(), with indexes */
		unsigned long h = hold;
		unsigned idx = h & 0xff;
		const unsigned char *p = in;

		for (int n = 0; n < 40; n++) {
			expected += table[idx].val;
			h >>= table[idx].bits;
			if (table[idx].op & 16)
				idx = *p++ & 0xff;
			else
				idx = h & 0xff;
		}
		state = decode(table, in, hold, 0xff, 40);
	}
	if (state != expected) {
		printf("decode %u != %u\n", state, expected);
		fail = 1;
	}
	for (unsigned long i = 0; i < 1000; i += 7) {
		unsigned long base = 0x10000, m = i & 0xff;

		if (scale1(base, i, 1, 0) != base + m + 1 || scale2(base, i, 1, 0) != base + 2 * m + 1 ||
		    scale4(base, i, 1, 0) != base + 4 * m + 1 || scale8(base, i, 1, 0) != base + 8 * m + 1 ||
		    scale3(base, i, 1, 0) != base + 3 * m + 1 || scale5(base, i, 1, 0) != base + 5 * m + 1 ||
		    shifted(base, i, 1, 0) != ((base + 8 * m) ^ 7) || scale4(base, i, 0, 99) != 100 ||
		    shifted(base, i, 0, 99) != (99 ^ 7)) {
			printf("scaled %lu\n", i);
			fail = 1;
		}
	}
	if (fail)
		puts("FAIL");
	else
		puts("ok");
	return fail;
}
