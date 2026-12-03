/* A record in memory aligned past 64 bytes, named and variadic, beside
   ordinary arguments, and as a result. */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
typedef struct {
	_Alignas(256) int a;
	int b;
} R;
__attribute__((noinline)) int take(int x, R r, int y)
{
	return x * 1000 + y + r.a * 7 + r.b * 11 +
	       (int)(((uintptr_t)&r) & 255);
}
__attribute__((noinline)) R twice(R r)
{
	r.a += r.a;
	r.b += r.b;
	return r;
}
__attribute__((noinline)) int vtake(int n, ...)
{
	va_list ap;
	va_start(ap, n);
	R r = va_arg(ap, R);
	int t = va_arg(ap, int);
	va_end(ap);
	return n + r.a + r.b + t;
}
int main(void)
{
	R r = { 3, 4 };
	printf("%d\n", take(1, r, 2));
	R w = twice(r);
	printf("%d %d\n", w.a, w.b);
	printf("%d\n", vtake(5, r, 9));
	return 0;
}
