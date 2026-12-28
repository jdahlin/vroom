/* __builtin_flt_rounds (FLT_ROUNDS) reads the current rounding mode, it is
 * not the constant 1: each FPCR.RMode gives C's value (CPython's floatobject.c).
 * x86-64's is the x87 control word's; a function that used it was left out
 * of the object without an error.  WebAssembly has one
 * mode, to nearest. */
#include <float.h>
#include <stdio.h>

#if defined(__aarch64__)
static unsigned long get_fpcr(void) { unsigned long v; __asm__ volatile("mrs %0, fpcr" : "=r"(v)); return v; }
static void set_fpcr(unsigned long v) { __asm__ volatile("msr fpcr, %0" : : "r"(v)); }

int main(void)
{
	unsigned long saved = get_fpcr();
	for (unsigned long rm = 0; rm < 4; rm++) {
		set_fpcr((saved & ~(3ul << 22)) | rm << 22);
		int r = FLT_ROUNDS;
		set_fpcr(saved);
		printf("rmode %lu: %d\n", rm, r);	/* 1 0 2 3 */
	}
	printf("default: %d\n", __builtin_flt_rounds());
	return 0;
}
#elif defined(__x86_64__)
int fesetround(int); /* <fenv.h>'s, which the suite's headers do not have */
int main(void)
{
	static const int modes[4] = {0, 0x400, 0x800, 0xc00};

	for (int rc = 0; rc < 4; rc++) {
		fesetround(modes[rc]);
		int r = FLT_ROUNDS;
		fesetround(modes[0]);
		printf("rmode %d: %d\n", rc, r);	/* 1 3 2 0 */
	}
	printf("default: %d\n", __builtin_flt_rounds());
	return 0;
}
#else
int main(void)
{
	printf("default: %d %d\n", FLT_ROUNDS, __builtin_flt_rounds());
	return 0;
}
#endif
