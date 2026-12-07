/* A loop-carried value compared with a byte or a word in memory: the compare may be done on the
 * byte (word) only when every value the parameter takes is a zero-extended byte (word) load.
 * Where one incoming value (the initial one) is wide, a narrow compare would wrongly match its
 * low byte against memory.  Output is compared with clang's and the checks fail the test. */
#include <stdio.h>

#define NOINLINE __attribute__((noinline))

static NOINLINE int find_narrow(unsigned char *s, unsigned char *m, int n)
{
	unsigned c = s[0];
	int i = 0;

	while (i < n && m[i] != c) {
		i++;
		c = s[i * 2];
	}
	return i;
}

static NOINLINE int find_wide(unsigned char *m, int n, unsigned start, unsigned char *s)
{
	unsigned c = start; /* may be 0x1ff: no byte equals it */
	int i = 0;

	while (i < n && m[i] != c) {
		i++;
		c = s[i];
	}
	return i;
}

static NOINLINE int find_word(unsigned short *s, unsigned short *m, int n)
{
	unsigned c = s[0];
	int i = 0;

	while (i < n && m[i] != c) {
		i++;
		c = s[i * 2];
	}
	return i;
}

static NOINLINE int find_word_wide(unsigned short *m, int n, unsigned start, unsigned short *s)
{
	unsigned c = start;
	int i = 0;

	while (i < n && m[i] != c) {
		i++;
		c = s[i];
	}
	return i;
}

/* a value carried round that is a byte on one path and wider on the other */
static NOINLINE int find_mixed(unsigned char *m, int n, unsigned char *s, unsigned wide)
{
	unsigned c = s[0];
	int i = 0;

	while (i < n && m[i] != c) {
		i++;
		if (i % 2)
			c = s[i];
		else
			c = s[i] + wide;
	}
	return i;
}

static int check(const char *what, int got, int want)
{
	if (got == want)
		return 0;
	printf("%s: %d, expected %d\n", what, got, want);
	return 1;
}

int main(void)
{
	unsigned char s[16] = {5, 0, 7, 0, 9, 0, 3, 0, 5, 0, 2, 0, 4, 0, 6, 0};
	unsigned char m[8] = {1, 2, 3, 4, 5, 6, 7, 8};
	unsigned char m2[8] = {5, 2, 3, 4, 5, 6, 7, 8};
	unsigned short ws[16] = {5, 0, 7, 0, 9, 0, 3, 0, 5, 0, 2, 0, 4, 0, 6, 0};
	unsigned short wm[8] = {1, 2, 3, 4, 5, 6, 7, 8};
	unsigned short wm2[8] = {5, 2, 3, 4, 5, 6, 7, 8};
	unsigned char sm[8] = {9, 9, 9, 9, 9, 9, 9, 5};
	int fail = 0;

	fail |= check("narrow", find_narrow(s, m, 8), 4);
	/* start 0x105: its low byte 5 matches m2[0] if compared narrowly, but the value never equals a byte */
	fail |= check("wide", find_wide(m2, 8, 0x105, s), 8);
	fail |= check("wide2", find_wide(m2, 8, 0x101, s), 8);
	fail |= check("word", find_word(ws, wm, 8), 4);
	fail |= check("word wide", find_word_wide(wm2, 8, 0x10005, ws), 8);
	fail |= check("word wide2", find_word_wide(wm2, 8, 0x5, ws), 0);
	fail |= check("mixed", find_mixed(sm, 8, s, 0x100), 8);
	fail |= check("mixed2", find_mixed(m2, 8, s, 0), 0);
	if (fail)
		puts("FAIL");
	else
		puts("ok");
	return fail;
}
