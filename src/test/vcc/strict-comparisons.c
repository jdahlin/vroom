//% flags -std=c23 -frounding-math
//% requires arch=x86_64
/* #1998, #2034: in a program that reads the floating-point environment `<` and
   its like raise "invalid" for a quiet NaN, == and isless do not, and nothing
   is compared that the source does not compare.  A wide _BitInt is rounded as
   fesetround says and raises "inexact". */
#pragma STDC FENV_ACCESS ON

/* (fenv.h's functions: the SSE and x87 status and control words) */
enum { INVALID = 1, INEXACT = 0x20, NEAREST = 0, DOWNWARD = 1, UPWARD = 2 };

static void exceptions_clear(void)
{
	unsigned control;

	__asm__ volatile("fnclex; stmxcsr %0" : "=m"(control));
	control &= ~0x3fu;
	__asm__ volatile("ldmxcsr %0" : : "m"(control));
}

static unsigned exceptions(void)
{
	unsigned control;
	unsigned short status;

	__asm__ volatile("fnstsw %1; stmxcsr %0" : "=m"(control), "=m"(status));
	return (control | status) & 0x3f;
}

static void rounding(unsigned mode)
{
	unsigned control;
	unsigned short x87;

	__asm__ volatile("fnstcw %1; stmxcsr %0" : "=m"(control), "=m"(x87));
	control = (control & ~0x6000u) | mode << 13;
	x87 = (x87 & ~0xc00u) | mode << 10;
	__asm__ volatile("fldcw %1; ldmxcsr %0" : : "m"(control), "m"(x87));
}

static int failed;

static void check(int value, int invalid)
{
	if (value || !!(exceptions() & INVALID) != invalid)
		failed++;
	exceptions_clear();
}

__attribute__((noinline)) static int ordered(double a, double b, double c)
{
	return a < b && b < c;
}

__attribute__((noinline)) static double rounded(unsigned _BitInt(193) x)
{
	return x;
}

__attribute__((noinline)) static long double extended(_BitInt(300) x)
{
	return x;
}

int main(void)
{
	volatile double nan = __builtin_nan(""), one = 1.0;
	volatile float nanf = __builtin_nanf("");

	exceptions_clear();
	check(nan < one, 1);
	check(nan <= one, 1);
	check(one > nan, 1);
	check(one >= nan, 1);
	check(nanf < 1.0f, 1);
	check(nan == one, 0);
	check(!(nan != one), 0);
	check(__builtin_isless(nan, one), 0);
	check(__builtin_isgreaterequal(nan, one), 0);
	check(__builtin_islessgreater(nan, one), 0);
	check(ordered(2.0, one, nan), 0);
	check(ordered(0.5, one, nan), 1);

	unsigned _BitInt(193) x = ((unsigned _BitInt(193))1 << 53) + 1;
	_BitInt(300) y = -(((_BitInt(300))1 << 200) + 1);
	rounding(UPWARD);
	if (rounded(x) != 0x1p53 + 2 || !(exceptions() & INEXACT))
		failed++;
	if (extended(y) != -0x1p200L)
		failed++;
	rounding(DOWNWARD);
	if (rounded(x) != 0x1p53 || extended(y) != -0x1.0000000000000002p200L)
		failed++;
	exceptions_clear();
	if (rounded(x - 1) != 0x1p53 || (exceptions() & INEXACT))
		failed++;
	rounding(NEAREST);
	return failed;
}
