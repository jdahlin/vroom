#include <stdarg.h>
#include "preserve.h"

static volatile long sink;

/* enough live values around calls to use temporaries and callee-saved registers */
static __attribute__((noinline)) long churn(long x)
{
	long a = x + 1, b = x * 3, c = x ^ 5, d = x - 7, e = x << 2, f = x | 9;
	double p = (double)a, q = (double)b, r = (double)c, s = (double)d;

	clobber();
	return a + b + c + d + e + f + (long)(p + q + r + s);
}

MOST void most_void(void) { sink = churn(1); clobber(); }
MOST int most_int(void) { clobber(); return 41; }
MOST struct two most_two(void) { struct two t = { 11, 12 }; clobber(); return t; }
MOST double most_double(void) { clobber(); return 2.5; }
MOST __int128 most_wide(void) { clobber(); return ((__int128)5 << 64) + 6; }
MOST struct big most_big(void) { struct big b = { { 1, 2, 3, 4 } }; clobber(); return b; }
MOST long most_args(long a, long b, long c, long d, long e, long f, long g, long h)
{
	clobber();
	return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g + 8 * h;
}
MOST long most_variadic(int n, ...)
{
	va_list ap;
	long s = 0;

	clobber();
	va_start(ap, n);
	for (int i = 0; i < n; i++)
		s = s * 10 + va_arg(ap, long);
	va_end(ap);
	return s;
}
MOST long most_tail(long x) { return churn(x); }
ALL void all_void(void) { sink = churn(2); clobber(); }
ALL int all_int(void) { clobber(); return 42; }
ALL double all_double(void) { clobber(); return 3.5; }
ALL struct two all_two(void) { struct two t = { 13, 14 }; clobber(); return t; }
ALL long all_args(long a, double b, long c, double d)
{
	clobber();
	return a + (long)(2 * b) + 3 * c + (long)(4 * d);
}
