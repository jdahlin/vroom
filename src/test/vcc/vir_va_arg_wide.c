/* va_arg through VIR of long double (binary128 on arm64 Linux), __int128
   and short vectors, in registers and on the stack, mixed with named
   arguments; the calls pass them as clang does. */
#include <stdarg.h>
#include <stdio.h>

typedef float f2 __attribute__((vector_size(8)));
typedef int i4 __attribute__((vector_size(16)));
typedef unsigned char c4 __attribute__((vector_size(4)));
typedef short s2 __attribute__((vector_size(4)));

__attribute__((noinline)) static long double ld_sum(int n, ...)
{
	va_list ap;
	long double s = 0;
	va_start(ap, n);
	for (int k = 0; k < n; k++)
		s += va_arg(ap, long double) * (k + 1);
	va_end(ap);
	return s;
}
__attribute__((noinline)) static __int128 i128_sum(int n, ...)
{
	va_list ap;
	__int128 s = 0;
	va_start(ap, n);
	for (int k = 0; k < n; k++) {
		int pad = va_arg(ap, int);
		s += va_arg(ap, __int128) * (k + 1) + pad;
	}
	va_end(ap);
	return s;
}
__attribute__((noinline)) static float vec_sum(int n, ...)
{
	va_list ap;
	float s = 0;
	va_start(ap, n);
	for (int k = 0; k < n; k++) {
		f2 a = va_arg(ap, f2);
		i4 b = va_arg(ap, i4);
		c4 c = va_arg(ap, c4);
		s2 d = va_arg(ap, s2);
		s += a[0] + a[1] * 2 + b[0] + b[3] * 3 + c[0] + c[3] * 5 +
		     d[0] + d[1] * 7;
	}
	va_end(ap);
	return s;
}

static void print128(__int128 v)
{
	unsigned __int128 u = (unsigned __int128)v;
	printf("%016llx%016llx\n", (unsigned long long)(u >> 64),
	       (unsigned long long)u);
}

int main(void)
{
	printf("%.6Lf\n", ld_sum(3, 1.5L, -2.25L, 1e30L));
	printf("%.6Lf\n", ld_sum(10, 1.0L, 2.0L, 3.0L, 4.0L, 5.0L, 6.0L, 7.0L,
				 8.0L, 9.0L, 10.0L));
	__int128 big = (__int128)0x123456789abcdefLL << 40;
	print128(i128_sum(2, 1, big, 2, -big / 3));
	print128(i128_sum(5, 1, big, 2, big, 3, big, 4, (__int128)-5, 5,
			  (__int128)7));
	f2 a = {1.5f, 2.5f};
	i4 b = {1, 2, 3, 4};
	c4 c = {1, 2, 3, 250};
	s2 d = {-3, 300};
	printf("%g\n", vec_sum(1, a, b, c, d));
	printf("%g\n", vec_sum(4, a, b, c, d, a, b, c, d, a, b, c, d, a, b, c,
			       d));
	return 0;
}
/* vcc-xfail-darwin: T-darwin-vtest, compile: cannot compile function 'main': VIR: an argument or result passed as a record: kind=19 sz= */
