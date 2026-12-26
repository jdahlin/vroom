/* a constant beside a vector of 128-bit elements always fits its element */
#include <stdio.h>

typedef __int128 S __attribute__((vector_size(16)));
typedef unsigned __int128 U __attribute__((vector_size(16)));

__attribute__((noinline)) static S f(S a)
{
	return (a + 5) * (__int128)-3 + (unsigned __int128)7;
}

__attribute__((noinline)) static U g(U a)
{
	return (a + (__int128)-18) ^ ~(unsigned __int128)0;
}

int main(void)
{
	S s = f((S){ 10 });
	U u = g((U){ 20 });
	printf("%lld %lld\n", (long long)s[0], (long long)(s[0] >> 64));
	printf("%lld %lld\n", (long long)u[0], (long long)(u[0] >> 64));
	return 0;
}
