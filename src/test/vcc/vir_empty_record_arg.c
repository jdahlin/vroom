/* An empty C record (size 0) as an argument, a variadic argument and a
   result: no register and no stack, as clang (SysV and AAPCS64). */
#include <stdarg.h>
#include <stdio.h>
typedef struct {
} E;
typedef struct {
	char x[3];
} T;
__attribute__((noinline)) int take(int a, E e, int b, E f, int c)
{
	(void)e;
	(void)f;
	return a * 100 + b * 10 + c;
}
__attribute__((noinline)) E make(int *p)
{
	E e;
	*p += 1;
	return e;
}
__attribute__((noinline)) int vtake(int n, ...)
{
	va_list ap;
	va_start(ap, n);
	E e = va_arg(ap, E);
	(void)e;
	int b = va_arg(ap, int);
	T t = va_arg(ap, T);
	E f = va_arg(ap, E);
	(void)f;
	int c = va_arg(ap, int);
	va_end(ap);
	return n + b + t.x[0] + t.x[2] + c;
}
int main(void)
{
	E e;
	int k = 0;
	T t = { { 1, 2, 3 } };
	E r = make(&k);
	(void)r;
	printf("%d\n", take(1, e, 2, e, 3));
	printf("%d\n", vtake(10, e, 20, t, e, 30));
	printf("%d\n", k);
	return 0;
}
