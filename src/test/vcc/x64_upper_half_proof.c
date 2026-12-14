/* vcc-requires: os=linux */  /* LP64: long is 64 bits (the Windows target is LLP64) */
/* The upper half of an i32 a register holds is known clear when a 32-bit operation made it:
 * through a loop's block parameter when every incoming value is clear, and through the
 * truncation of an i64 whose high 32 bits are known zero.  Where the proof does not hold the
 * widening must stay: a carried value that starts as a negative signed byte, and a
 * truncation of a value shifted right by less than 32 bits in all. */
#include <stdio.h>

static __attribute__((noinline)) unsigned long braid(const unsigned *t, const unsigned long *w, long n)
{
	unsigned c = 0;

	while (n--) {
		unsigned long x = c ^ *w++;

		c = t[x & 0xff] ^ t[256 + ((x >> 8) & 0xff)] ^ (unsigned)(x >> 16);
	}
	return c;
}

/* the carried value starts from a signed byte: not clear, widened every round */
static __attribute__((noinline)) unsigned long braid_signed(const unsigned *t, const signed char *p,
							    const unsigned long *w, long n)
{
	unsigned c = (unsigned)(int)p[0];

	while (n--) {
		unsigned long x = c ^ *w++;

		c = t[x & 0xff] ^ t[256 + ((x >> 8) & 0xff)] ^ (unsigned)(x >> 16);
	}
	return (unsigned long)c + 1;
}

/* a carried value some incoming edge of which is wide in its top half: c is (unsigned) of a
 * 64-bit load on the first round */
static __attribute__((noinline)) unsigned long carried_trunc(const unsigned long *w, long n)
{
	unsigned c = (unsigned)w[0];
	unsigned long sum = 0;

	for (long i = 1; i < n; i++) {
		sum += c;
		c = c ^ (unsigned)(w[i] >> 5);
	}
	return sum + c;
}

static __attribute__((noinline)) unsigned long last(const unsigned *t, unsigned long data, unsigned long word)
{
	for (int k = 0; k < 8; k++)
		data = (data >> 8) ^ t[data & 0xff];
	return (unsigned)data ^ word;
}

/* three rounds leave 24 high bits clear, not 32: the truncation is widened */
static __attribute__((noinline)) unsigned long last3(const unsigned *t, unsigned long data, unsigned long word)
{
	for (int k = 0; k < 3; k++)
		data = (data >> 8) ^ t[data & 0xff];
	return (unsigned)data + word;
}

/* a shift by 24 of a full i64: truncated, then widened */
static __attribute__((noinline)) unsigned long shift24(unsigned long data)
{
	unsigned long high = data >> 24;

	return (unsigned long)(unsigned)high;
}

int main(void)
{
	unsigned t[512];
	unsigned long w[64];
	signed char sb[2] = {-7, 3};

	for (unsigned i = 0; i < 512; i++)
		t[i] = i * 0x9e3779b1u + (i >> 3);
	for (unsigned i = 0; i < 64; i++)
		w[i] = (i + 1) * 0x9e3779b97f4a7c15ul;
	printf("braid %lx\n", braid(t, w, 64));
	printf("braid_signed %lx\n", braid_signed(t, sb, w, 64));
	printf("carried_trunc %lx\n", carried_trunc(w, 64));
	printf("last %lx\n", last(t, 0xfedcba9876543210ul, 0x1234567800000000ul));
	printf("last3 %lx\n", last3(t, 0xfedcba9876543210ul, 0x1234567800000000ul));
	printf("shift24 %lx\n", shift24(0xfedcba9876543210ul));
	return 0;
}
