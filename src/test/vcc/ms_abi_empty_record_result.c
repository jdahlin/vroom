/* An empty C record returned by an ms_abi function: through a hidden address
   in rcx, as clang, so the arguments start in rdx.  The signature had no
   result, and vcc stopped with an internal error. */
#include <stdio.h>

#if defined(__x86_64__) && !defined(_WIN32)
typedef struct {
} E;
#define MS __attribute__((ms_abi, noinline))
static int seen;

MS static E one(int a)
{
	E r;
	seen = a;
	return r;
}
MS static E many(int a, int b, int c, double d, int e, double f)
{
	E r;
	seen = a + 10 * b + 100 * c + 1000 * (int)d + 10000 * e +
	       100000 * (int)f;
	return r;
}
MS static E forward(int a)
{
	return one(a + 1);
}
static E MS (*volatile indirect)(int) = one;

int main(void)
{
	one(3);
	printf("%d\n", seen);
	many(1, 2, 3, 4.0, 5, 6.0);
	printf("%d\n", seen);
	forward(7);
	printf("%d\n", seen);
	indirect(9);
	printf("%d\n", seen);
	return 0;
}
#else
int main(void)
{
	puts("3\n654321\n8\n9");
	return 0;
}
#endif
