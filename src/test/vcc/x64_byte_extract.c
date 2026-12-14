/* vcc-requires: os=linux */  /* LP64: long is 64 bits (the Windows target is LLP64) */
/* The byte of a 64-bit word as an index: (w >> k) & m.  A 32-bit shift gives the bits the
 * mask keeps only when the mask has no bit at or above 32 - k; bits 8-15 of rax, rcx, rdx
 * and rbx are read as a high byte register (movzbl %ah, ...).  The words have bits above
 * bit 31 set, so a shift that is 32-bit where the mask is wider, or a high byte read of the
 * wrong register, gives another value.  Output is compared with clang's. */
#include <stdio.h>

#define NOINLINE __attribute__((noinline))

static NOINLINE unsigned long b24(unsigned long w) { return (w >> 24) & 0xff; }
static NOINLINE unsigned long b24wide(unsigned long w) { return (w >> 24) & 0x1ff; }
static NOINLINE unsigned long b28(unsigned long w) { return (w >> 28) & 0xf; }
static NOINLINE unsigned long b28wide(unsigned long w) { return (w >> 28) & 0xff; }
static NOINLINE unsigned long b31(unsigned long w) { return (w >> 31) & 1; }
static NOINLINE unsigned long b31two(unsigned long w) { return (w >> 31) & 3; }
static NOINLINE unsigned long b1(unsigned long w) { return (w >> 1) & 0x7fffffff; }
static NOINLINE unsigned long b1over(unsigned long w) { return (w >> 1) & 0x80000000; }
/* the shifted value has another use: the shift stays 64-bit */
static NOINLINE unsigned long b24twice(unsigned long w, unsigned long *out)
{
	unsigned long s = w >> 24;

	*out = s;
	return s & 0xff;
}

/* bits 8-15 of a value in each of rax, rcx, rdx, rbx and in other registers */
static NOINLINE unsigned long b8(unsigned long w) { return (w >> 8) & 0xff; }
static NOINLINE unsigned long b8_d(unsigned long a, unsigned long b, unsigned long c, unsigned long d)
{
	return ((a >> 8) & 0xff) * 1 + ((b >> 8) & 0xff) * 3 + ((c >> 8) & 0xff) * 5 + ((d >> 8) & 0xff) * 7;
}
static NOINLINE unsigned long b8_many(unsigned long a, unsigned long b, unsigned long c, unsigned long d,
				      unsigned long e, unsigned long f)
{
	unsigned t[256];

	for (int i = 0; i < 256; i++)
		t[i] = i * 0x01010101u + 5;
	return t[(a >> 8) & 0xff] + 2ul * t[(b >> 8) & 0xff] + 3ul * t[(c >> 8) & 0xff] +
	       4ul * t[(d >> 8) & 0xff] + 5ul * t[(e >> 8) & 0xff] + 6ul * t[(f >> 8) & 0xff];
}
static NOINLINE unsigned long word(unsigned long x) { return x * 0x9e3779b97f4a7c15ul; }
static NOINLINE unsigned long b8_call(unsigned long x)
{
	unsigned long w = word(x);

	return ((w >> 8) & 0xff) + (w & 0xff) * 1000;
}
static NOINLINE unsigned long b8_kept(unsigned long x, unsigned long y)
{
	/* across a call: the values live in callee-saved registers (rbx among them) */
	unsigned long a = word(x), b = word(y);
	unsigned long r = ((a >> 8) & 0xff) + ((b >> 8) & 0xff) * 256;

	return r + word(r) % 1000;
}

int main(void)
{
	unsigned long words[] = {0x0123456789abcdeful, 0xfedcba9876543210ul, 0xfffffffffffffffful,
				 0x8000000180000001ul, 0x00000000ffffff00ul,   0x1ff000000ul};

	for (unsigned i = 0; i < sizeof words / sizeof words[0]; i++) {
		unsigned long w = words[i], s;

		printf("%lx: %lx %lx %lx %lx %lx %lx %lx %lx", w, b24(w), b24wide(w), b28(w), b28wide(w), b31(w),
		       b31two(w), b1(w), b1over(w));
		unsigned long t = b24twice(w, &s);

		printf(" %lx %lx", t, s);
		printf(" %lx %lx %lx %lx\n", b8(w), b8_d(w, w >> 3, w >> 5, w >> 9),
		       b8_many(w, w + 1, w * 3, w >> 7, w ^ 0xff00, ~w), b8_call(w));
		printf("  %lx\n", b8_kept(w, w >> 1));
	}
	return 0;
}
