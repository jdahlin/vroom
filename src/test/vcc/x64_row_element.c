/* An element of a constant row of a table, t[K][i] (zlib's crc32 braid): the lowering folds
 * the row's displacement, the index and its scale into one operand, K*1024(t,i,4).  A wrong
 * displacement or scale reads another element, so every element is checked against the
 * flat index. */
#include <stdio.h>

static unsigned table[4][256];
static unsigned flat[4 * 256]; /* the same values, indexed flat: the reference */

static __attribute__((noinline)) unsigned row0(const unsigned (*t)[256], unsigned long w)
{
	return t[0][w & 0xff];
}

static __attribute__((noinline)) unsigned row3(const unsigned (*t)[256], unsigned long w)
{
	return t[3][(w >> 8) & 0xff];
}

static __attribute__((noinline)) unsigned rows(const unsigned (*t)[256], unsigned long w, unsigned long v)
{
	return t[1][w & 0xff] ^ t[1][v & 0xff] ^ t[2][(w >> 8) & 0xff] ^ t[2][(v >> 8) & 0xff];
}

int main(void)
{
	int fail = 0;

	for (unsigned r = 0; r < 4; r++)
		for (unsigned i = 0; i < 256; i++)
			flat[r * 256 + i] = table[r][i] = (r + 1) * 0x01010101u * (i + 1) + i * 7 + r;
	for (unsigned long w = 0; w < 65536; w += 3) {
		unsigned long v = w * 2654435761ul;

		if (row0(table, w) != flat[w & 0xff]) {
			printf("row0 %lu\n", w);
			fail = 1;
		}
		if (row3(table, w) != flat[3 * 256 + ((w >> 8) & 0xff)]) {
			printf("row3 %lu\n", w);
			fail = 1;
		}
		if (rows(table, w, v) != (flat[256 + (w & 0xff)] ^ flat[256 + (v & 0xff)] ^
					  flat[512 + ((w >> 8) & 0xff)] ^ flat[512 + ((v >> 8) & 0xff)])) {
			printf("rows %lu\n", w);
			fail = 1;
		}
	}
	if (fail)
		puts("FAIL");
	else
		puts("ok");
	return fail;
}
