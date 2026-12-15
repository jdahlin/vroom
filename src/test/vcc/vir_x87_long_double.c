/* x86-64's x87 long double through VIR: arithmetic, negation,
   comparisons (NaN), conversions to and from float, double and every
   integer width, by value (in memory in, st(0) out), variadic, records of
   one, complex long double (st(0), st(1)), and the same on arm64's
   binary128. */
#include <stdarg.h>
#include <stdio.h>
typedef long double L;
struct one {
	L x;
};
__attribute__((noinline)) L add(L a, L b)
{
	return a + b;
}
__attribute__((noinline)) L ops(L a, L b, int k)
{
	switch (k) {
	case 0:
		return a - b;
	case 1:
		return a * b;
	case 2:
		return a / b;
	case 3:
		return -a;
	default:
		if (a < 0)
			a = -a;
		return a + b;
	}
}
__attribute__((noinline)) int cmp(L a, L b)
{
	return (a < b) | (a <= b) << 1 | (a > b) << 2 | (a >= b) << 3 |
	       (a == b) << 4 | (a != b) << 5 | __builtin_isunordered(a, b) << 6 |
	       (!a) << 7 | ((_Bool)a) << 8;
}
__attribute__((noinline)) struct one rec(struct one o, int i, L m)
{
	o.x = o.x * i + m;
	return o;
}
__attribute__((noinline)) _Complex long double cx(_Complex long double z,
						    L s)
{
	return z * s + 1;
}
__attribute__((noinline)) L sum(int n, ...)
{
	va_list ap;
	L s = 0;
	va_start(ap, n);
	for (int i = 0; i < n; i++)
		s += va_arg(ap, L);
	va_end(ap);
	return s;
}
__attribute__((noinline)) void convs(L x)
{
	printf("convs %d %ld %d %d\n", (int)x, (long)x, (signed char)x, (short)x);
}
__attribute__((noinline)) void convu(L x)
{
	printf("convu %lu %g\n", (unsigned long)x, (double)x);
}
__attribute__((noinline)) void conv(L x)
{
	printf("conv %d %u %ld %lu %d %d %u %g %g\n", (int)x, (unsigned)x,
	       (long)x, (unsigned long)x, (signed char)x, (short)x,
	       (unsigned short)x, (double)x, (float)x);
}
__attribute__((noinline)) L from(long a, unsigned long b, int c, unsigned d,
				 short e, double f, float g)
{
	return (L)a + (L)b + (L)c + (L)d + (L)e + (L)f + (L)g;
}
static void pl(const char *s, L x)
{
	printf("%s %.21Lg\n", s, x);
}
int main(void)
{
	volatile L a = 1.5L, b = 1e30L, z = 0;
	L n = z / z;
	pl("add", add(a, b));
	for (int k = 0; k < 5; k++)
		pl("ops", ops(a, b, k));
	pl("third", ops(1, 3, 2));
	printf("cmp %x %x %x %x %x\n", cmp(a, b), cmp(b, a), cmp(a, a),
	       cmp(n, a), cmp(z, z));
	struct one o = rec((struct one){ a }, 3, b);
	pl("rec", o.x);
	_Complex long double w = cx(a + 2.0Li, 4);
	pl("re", __real__ w);
	pl("im", __imag__ w);
	pl("sum", sum(3, a, b, (L)7));
	conv(a * 50);
	convs(-a * 50);
	convu(12345678901234567890.0L);
	convu(9223372036854775808.0L);
	pl("from", from(-3, 18446744073709551615ul, -7, 4000000000u, -2, 0.25,
			0.5f));
	pl("fromneg", from(0, 9223372036854775809ul, 0, 0, 0, 0, 0));
	return 0;
}
/* vcc-xfail-darwin: T-darwin-vtest, compile: cannot compile function 'add': VIR: an argument or result passed as a record: kind=19 sz=8 */
