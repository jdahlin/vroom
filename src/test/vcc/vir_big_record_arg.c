/* Records over 1 KB by value: argument, variadic argument and result. */
#include <stdarg.h>
#include <stdio.h>
typedef struct {
	int v[1500];
} B;
static B g;
__attribute__((noinline)) int sum(int k, B b, int m)
{
	int s = k + m;
	for (int i = 0; i < 1500; i++)
		s += b.v[i];
	b.v[0] = 0; /* the callee's copy */
	return s;
}
__attribute__((noinline)) B make(int x)
{
	B b;
	for (int i = 0; i < 1500; i++)
		b.v[i] = x + i;
	return b;
}
__attribute__((noinline)) int vsum(int n, ...)
{
	va_list ap;
	va_start(ap, n);
	B b = va_arg(ap, B);
	int t = va_arg(ap, int);
	va_end(ap);
	return n + b.v[0] + b.v[1499] + t;
}
int main(void)
{
	g = make(3);
	printf("%d\n", sum(1, g, 2));
	printf("%d %d\n", g.v[0], vsum(5, g, 7));
	return 0;
}
