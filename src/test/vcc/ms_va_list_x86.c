/* __builtin_ms_va_list on x86_64-linux-gnu: started in an ms_abi function,
   copied, read and passed by value to System V functions (a char *: the
   va builtins take a scalar's address, so it lives in memory) */
#include <stdio.h>

#if defined(__x86_64__) && !defined(_WIN32)
__attribute__((noinline)) static void copy(__builtin_ms_va_list *d,
                                           __builtin_ms_va_list s)
{
	__builtin_ms_va_copy(*d, s);
}

__attribute__((noinline)) static long next_long(__builtin_ms_va_list *s)
{
	return __builtin_va_arg(*s, long);
}

__attribute__((noinline)) static double sum(int n, __builtin_ms_va_list s)
{
	double t = 0;
	for (int i = 0; i < n; i++)
		t += i % 2 ? __builtin_va_arg(s, double) : __builtin_va_arg(s, int);
	__builtin_ms_va_end(s);
	return t;
}

__attribute__((ms_abi, noinline)) static double ms_variadic(int n, ...)
{
	__builtin_ms_va_list a, b;
	__builtin_ms_va_start(a, n);
	copy(&b, a);
	double first = sum(n, a);
	double second = sum(n, b);
	__builtin_ms_va_end(a);
	return first * 1000 + second;
}

__attribute__((ms_abi, noinline)) static long ms_longs(int n, ...)
{
	__builtin_ms_va_list a;
	long t = 0;
	__builtin_ms_va_start(a, n);
	for (int i = 0; i < n; i++)
		t = t * 10 + next_long(&a);
	__builtin_ms_va_end(a);
	return t;
}

int main(void)
{
	printf("%.1f\n", ms_variadic(6, 1, 2.5, 3, 4.5, 5, 6.5));
	printf("%ld\n", ms_longs(7, 1L, 2L, 3L, 4L, 5L, 6L, 7L));
	return 0;
}
#else
int main(void)
{
	printf("22522.5\n1234567\n");
	return 0;
}
#endif
